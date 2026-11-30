#pragma once

#include "EditorPreview.hpp"
#include "SpriteShape.hpp"
#include <charconv>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>

namespace picker::editor {
using namespace geode::prelude;

class ObjectRecord {
    std::map<int,std::string> m_data;
    bool m_valid=false;
public:
    explicit ObjectRecord(std::string_view data) {
        if (!data.empty() && data.back()==';') data.remove_suffix(1);
        if (data.empty() || data.find(';')!=data.npos || data.size()>16384) return;
        for (;;) {
            auto split=data.find(',');
            if (split==data.npos) return;
            auto keyText=data.substr(0,split);
            int key=0;
            auto parsed=std::from_chars(keyText.data(),keyText.data()+keyText.size(),key);
            if (parsed.ec!=std::errc{} || parsed.ptr!=keyText.data()+keyText.size() || key<1) return;
            data.remove_prefix(split+1);
            auto end=data.find(',');
            if (!m_data.emplace(key,data.substr(0,end)).second) return;
            if (end==data.npos) break;
            data.remove_prefix(end+1);
        }
        m_valid=m_data.contains(1) && m_data.contains(2) && m_data.contains(3);
    }
    bool valid() const { return m_valid; }
    std::optional<double> number(int key) const {
        auto it=m_data.find(key);
        if (it==m_data.end() || it->second.empty()) return {};
        const auto& v=it->second;
        double n=0;
        auto parsed=std::from_chars(v.data(),v.data()+v.size(),n);
        if (parsed.ec!=std::errc{} || parsed.ptr!=v.data()+v.size() || !std::isfinite(n)) return {};
        return n;
    }
    std::string key(bool keepGeometry) const {
        std::string signature;
        for (auto const& [key,value]:m_data) {
            if (!keepGeometry && (key==2 || key==3 || key==32 || key==128 || key==129)) continue;
            signature+=std::to_string(key)+','+value+',';
        }
        return signature;
    }
    std::string placed(double offset,std::optional<opt::Rect> sized={},double width=0,double height=0) const {
        auto values=m_data;
        auto x=number(2);
        if (!m_valid || !x || !number(3) || !std::isfinite(*x+offset) || std::abs(*x+offset)>2000000.) return {};
        values[2]=fmt::format("{:.9g}",*x+offset);
        if (sized) {
            if (width<=0 || height<=0) return {};
            auto newX=opt::units(sized->left+sized->right)/2+offset;
            if (std::abs(newX)>2000000.) return {};
            values[2]=fmt::format("{:.9g}",newX);
            values[3]=fmt::format("{:.9g}",opt::units(sized->bottom+sized->top)/2);
            values.erase(32);
            values[128]=fmt::format("{:.9g}",sized->width()/width);
            values[129]=fmt::format("{:.9g}",sized->height()/height);
        }
        std::string out;
        for (auto const& [key,value]:values) {
            if (!out.empty()) out.push_back(',');
            out+=std::to_string(key)+','+value;
        }
        out.push_back(';');
        return out;
    }
};

inline std::optional<opt::Rect> rectangle(CCRect box) {
    auto left=opt::coordinate(box.getMinX()), right=opt::coordinate(box.getMaxX());
    auto bottom=opt::coordinate(box.getMinY()), top=opt::coordinate(box.getMaxY());
    if (!left || !right || !bottom || !top) return {};
    opt::Rect shape{*left,*bottom,*right,*top};
    return shape.valid()?std::optional(shape):std::nullopt;
}
inline opt::Rect safeFootprint(CCRect box) {
    auto clamp=[](float f){ return double(std::clamp(f,-2000000.f,2000000.f))*opt::precision; };
    if (!std::isfinite(box.origin.x) || !std::isfinite(box.origin.y) ||
        !std::isfinite(box.size.width) || !std::isfinite(box.size.height)) return {};
    return {static_cast<opt::Coord>(std::floor(clamp(box.getMinX()))),static_cast<opt::Coord>(std::floor(clamp(box.getMinY()))),
        static_cast<opt::Coord>(std::ceil(clamp(box.getMaxX()))),static_cast<opt::Coord>(std::ceil(clamp(box.getMaxY())))};
}
inline bool occupiedSprite(CCSprite* sprite) {
    return sprite && sprite->isVisible() && sprite->getOpacity()>0;
}
inline bool opaqueMix(GameObject* object,GJEffectManager* effects) {
    if (object->getOpacity()!=255 || object->getBlendFunc().dst==GL_ONE || occupiedSprite(object->m_glowSprite)) return false;
    if (!effects) return false;
    for (auto part:{object->m_baseColor,object->m_detailColor}) {
        if (part && part->m_defaultColorID) {
            if (auto sprite=effects->getColorSprite(part->getColorMode())) {
                if (sprite->m_opacity!=255 || (sprite->m_colorAction && sprite->m_colorAction->m_blending)) return false;
            }
        }
    }
    return true;
}
inline bool sameRect(CCRect a,CCRect b) {
    return std::abs(a.getMinX()-b.getMinX())<.008f && std::abs(a.getMaxX()-b.getMaxX())<.008f &&
        std::abs(a.getMinY()-b.getMinY())<.008f && std::abs(a.getMaxY()-b.getMaxY())<.008f;
}
inline bool normalAngle(float x) { return std::isfinite(x) && std::abs(std::remainder(x,360.f))<.0001f; }
inline bool resizable(GameObject* object) {
    return std::isfinite(object->m_scaleX) && object->m_scaleX>0 && std::isfinite(object->m_scaleY) && object->m_scaleY>0 &&
        normalAngle(object->getRotationX()) && normalAngle(object->getRotationY()) && object->getSkewX()==0 &&
        object->getSkewY()==0 && !object->isFlipX() && !object->isFlipY();
}
inline std::bitset<10000> animatedGroups(LevelEditorLayer* layer,bool needed) {
    std::bitset<10000> used;
    if (!needed || !layer->m_objects) return used;
    auto add=[&](int id){ if (id>0 && id<int(used.size())) used.set(static_cast<std::size_t>(id)); };
    auto objects=layer->m_objects;
    for (unsigned i=0;i<objects->count();++i) {
        auto obj=static_cast<GameObject*>(objects->objectAtIndex(i));
        if (obj && obj->isTrigger()) {
            if (auto effect=typeinfo_cast<EffectGameObject*>(obj)) {
                add(effect->m_targetGroupID);
                add(effect->m_centerGroupID);
            }
        }
    }
    return used;
}
inline bool hasActiveGroup(GameObject* object,std::bitset<10000> const& used) {
    if (!object->m_groups) return false;
    auto ids=reinterpret_cast<short const*>(object->m_groups);
    for (int i=0;i<std::clamp(int(object->m_groupCount),0,1000);++i) {
        int id=ids[i];
        if (id>0 && id<int(used.size()) && used.test(static_cast<std::size_t>(id))) return true;
    }
    return false;
}

class Draft {
    struct Original {
        Ref<GameObject> object;
        ObjectRecord data;
    };
    LevelEditorLayer* m_editor=nullptr;
    SpriteShapes m_atlas;
    std::vector<Original> m_sources;
    std::vector<Ref<GameObject>> m_selected;
    std::vector<opt::Piece> m_shapes;
    double m_offset=0;
public:
    static constexpr unsigned limit=1600;
    unsigned selectionCount=0;
    unsigned eligible=0,hitboxes=0,omitted=0;
    std::string error;

    explicit Draft(LevelEditorLayer* layer) : m_editor(layer) {
        auto chosen=layer && layer->m_editorUI ? layer->m_editorUI->getSelectedObjects() : nullptr;
        selectionCount=chosen?chosen->count():0;
        if (!layer || selectionCount<2) { error="Selecciona al menos dos objetos en el editor."; return; }
        if (selectionCount>limit) { error="Para evitar pausas, selecciona hasta 1.600 objetos."; return; }
        m_sources.reserve(selectionCount);
        m_shapes.reserve(selectionCount);
        m_selected.reserve(selectionCount);
        std::unordered_map<std::string,unsigned> styles,duplicates;
        opt::Rect total;
        auto effects=layer->m_effectManager;
        bool needsGroups=false;
        for (unsigned i=0;i<selectionCount;++i) {
            auto obj=static_cast<GameObject*>(chosen->objectAtIndex(i));
            if (obj && obj->m_groupCount) { needsGroups=true; break; }
        }
        auto activeGroups=animatedGroups(layer,needsGroups);
        for (unsigned i=0;i<selectionCount;++i) {
            auto obj=static_cast<GameObject*>(chosen->objectAtIndex(i));
            if (!obj) { error="La seleccion contiene un objeto que ya no existe."; return; }
            m_selected.emplace_back(obj);
            if (obj->isTrigger()) { ++omitted; continue; }
            auto serialized=obj->getSaveString(layer);
            ObjectRecord record(std::string_view(serialized.c_str(),serialized.size()));
            if (!record.valid() || !record.number(2) || !record.number(3)) {
                error="Un objeto no se puede copiar sin perder sus propiedades.";
                return;
            }
            auto source=m_sources.size();
            auto visual=obj->boundingBox();
            auto footprint=safeFootprint(visual);
            if (!footprint.valid()) {
                auto p=obj->getPosition();
                footprint=safeFootprint(CCRect{p.x-15,p.y-15,30,30});
            }
            if (obj->m_glowSprite && obj->m_glowSprite->isVisible()) {
                footprint.left-=15*static_cast<opt::Coord>(opt::precision);
                footprint.right+=15*static_cast<opt::Coord>(opt::precision);
                footprint.bottom-=15*static_cast<opt::Coord>(opt::precision);
                footprint.top+=15*static_cast<opt::Coord>(opt::precision);
            }
            if (footprint.valid()) total=total.valid()?opt::bounds(total,footprint):footprint;
            opt::Piece piece{footprint,source,i};
            auto [z,order]=preview::renderOrder({obj,{}});
            piece.depth=static_cast<std::int64_t>(z)*4294967296LL+order;
            auto kind=obj->getType();
            bool solid=!obj->m_isNoTouch && kind==GameObjectType::Solid;
            bool slope=!obj->m_isNoTouch && kind==GameObjectType::Slope;
            bool decoration=!solid && !slope && (obj->m_isNoTouch || obj->m_isDecoration || obj->m_isDecoration2);
            piece.hitbox=solid || slope;
            auto rect=rectangle(visual);
            if (rect && (decoration || piece.hitbox) && opaqueMix(obj,effects) && !hasActiveGroup(obj,activeGroups)) {
                auto shape=m_atlas.inspect(obj);
                auto second=occupiedSprite(obj->m_colorSprite)?obj->m_colorSprite:nullptr;
                auto detail=second?m_atlas.inspect(second):nullptr;
                auto bits=[](auto const* p){return reinterpret_cast<std::uintptr_t>(p);};
                bool stockPixel=obj->m_objectID>=3092 && obj->m_objectID<=3097;
                bool binary=shape?shape->binary:stockPixel && !second;
                if (binary && (!second || (detail && detail->binary && second->getOpacity()==255 && second->getBlendFunc().dst!=GL_ONE))) {
                    auto key=fmt::format("{}|{}|{}|{}",record.key(true),piece.depth,bits(shape),bits(detail));
                    piece.duplicate=duplicates.try_emplace(std::move(key),static_cast<unsigned>(duplicates.size()+1)).first->second;
                }
                auto size=obj->getContentSize();
                bool rectangular=shape?shape->rectangular:stockPixel && !second;
                CCRect local{0,0,size.width,size.height};
                bool detailFits=!second || (detail && detail->rectangular && rectangular &&
                    sameRect(second->boundingBox(),second->getParent()==obj?local:visual));
                bool acceptsGeometry=detailFits && !slope && resizable(obj) &&
                    (rectangular || (decoration && shape && shape->simpleInk && !second));
                if (solid) acceptsGeometry=acceptsGeometry && rectangular && sameRect(visual,obj->getObjectRect());
                if (acceptsGeometry && size.width>0 && size.height>0 &&
                    std::abs(opt::units(rect->left+rect->right)/2-*record.number(2))<.015 &&
                    std::abs(opt::units(rect->bottom+rect->top)/2-*record.number(3))<.015) {
                    auto key=fmt::format("{}|{}|{}|{}|{}",record.key(false),piece.depth,bits(shape),bits(detail),piece.hitbox);
                    piece.style=styles.try_emplace(std::move(key),static_cast<unsigned>(styles.size()+1)).first->second;
                    piece.rect=*rect;
                    piece.unitWidth=rect->width()/obj->m_scaleX;
                    piece.unitHeight=rect->height()/obj->m_scaleY;
                    piece.shape=shape;
                    if (solid) ++hitboxes;
                }
            }
            m_shapes.push_back(piece);
            m_sources.push_back({Ref<GameObject>(obj),std::move(record)});
        }
        if (m_sources.empty()) { error="No hay objetos para copiar; los triggers se omiten."; return; }
        if (!total.valid()) { error="No se pudo calcular el area del dibujo."; return; }
        m_offset=std::ceil((total.width()+45.)/15.)*15.;
        opt::guardDrawOrder(m_shapes);
        eligible=static_cast<unsigned>(std::count_if(m_shapes.begin(),m_shapes.end(),[](auto const& p){return p.style || p.duplicate;}));
    }
    opt::Plan plan(unsigned percent,bool visual=false) const {
        if (!error.empty()) return {};
        return opt::shrink(m_shapes,percent,visual);
    }
    std::vector<preview::Item> previewFor(opt::Plan const& plan,unsigned cap) const {
        std::vector<preview::Item> out;
        out.reserve(std::min<std::size_t>(cap,plan.pieces.size()));
        for (auto const& piece:plan.pieces) {
            if (out.size()>=cap) break;
            out.push_back({m_sources[piece.source].object.data(),piece.merged?std::optional(piece.rect):std::nullopt});
        }
        return out;
    }
    unsigned createCopy(opt::Plan const& plan) const {
        auto layer=preview::editorLayer();
        if (!layer || layer!=m_editor || !error.empty() || plan.pieces.empty() || !layer->m_editorUI) return 0;
        auto selected=layer->m_editorUI->getSelectedObjects();
        if (!selected || selected->count()!=m_selected.size()) return 0;
        for (unsigned i=0;i<selected->count();++i) {
            if (selected->objectAtIndex(i)!=m_selected[i].data()) return 0;
        }
        for (auto const& source:m_sources) {
            auto original=source.object.data();
            auto live=original->getSaveString(layer);
            ObjectRecord current(std::string_view(live.c_str(),live.size()));
            if (!current.valid() || current.key(true)!=source.data.key(true)) return 0;
        }
        std::string data;
        for (auto const& piece:plan.pieces) {
            auto serialized=m_sources[piece.source].data.placed(m_offset,piece.merged?std::optional(piece.rect):std::nullopt,
                piece.unitWidth,piece.unitHeight);
            if (serialized.empty()) return 0;
            data+=serialized;
        }
        using NativeString=decltype(std::declval<GameObject*>()->getSaveString(layer));
        auto pasted=layer->m_editorUI->pasteObjects(NativeString(data.c_str()),false,false);
        return pasted?pasted->count():0;
    }
};
}
