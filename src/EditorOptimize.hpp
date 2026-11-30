#pragma once

#include "EditorPreview.hpp"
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
    std::optional<std::string> style() const {
        std::string signature;
        for (auto const& [key,value]:m_data) switch(key) {
            case 1: case 2: case 3: case 32: case 128: case 129: break;
            case 4: case 5: case 6:
                if (number(key)!=0.) return {};
                break;
            case 20: case 21: case 22: case 24: case 25: case 41: case 42: case 43: case 44:
            case 57: case 64: case 67: case 93: case 103:
                signature+=std::to_string(key)+','+value+',';
                break;
            default: return {};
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
            values[2]=fmt::format("{:.9g}",opt::units(sized->left+sized->right)/2+offset);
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

inline bool decorative(GameObject* object) {
    return object && !object->isTrigger() && (object->m_isDecoration || object->m_isDecoration2);
}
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
inline bool flatPixel(GameObject* object,GJEffectManager* effects) {
    auto id=object->m_objectID;
    if (id<3092 || id>3097 || object->m_groupCount || !std::isfinite(object->m_scaleX) || !std::isfinite(object->m_scaleY) ||
        object->m_scaleX<=0 || object->m_scaleY<=0 || object->getRotationX()!=0 || object->getRotationY()!=0 ||
        object->getSkewX()!=0 || object->getSkewY()!=0 || object->isFlipX() || object->isFlipY() || object->getOpacity()!=255 ||
        object->getBlendFunc().dst==GL_ONE || (object->m_glowSprite && object->m_glowSprite->isVisible())) return false;
    if (!effects) return false;
    for (auto part:{object->m_baseColor,object->m_detailColor}) {
        if (part && part->m_defaultColorID) {
            if (auto sprite=effects->getColorSprite(part->getColorMode())) {
                if (sprite->m_opacity!=255 || (sprite->m_colorAction && sprite->m_colorAction->m_blending)) return false;
            }
        }
    }
    auto size=object->getContentSize();
    return size.width>0 && size.height>0;
}

class Draft {
    struct Original {
        Ref<GameObject> object;
        ObjectRecord data;
    };
    LevelEditorLayer* m_editor=nullptr;
    std::vector<Original> m_sources;
    std::vector<opt::Piece> m_shapes;
    double m_offset=0;
public:
    static constexpr unsigned limit=1200;
    unsigned selectionCount=0;
    unsigned eligible=0,unsafe=0;
    std::string error;

    explicit Draft(LevelEditorLayer* layer) : m_editor(layer) {
        auto chosen=layer && layer->m_editorUI ? layer->m_editorUI->getSelectedObjects() : nullptr;
        selectionCount=chosen?chosen->count():0;
        if (!layer || selectionCount<2) { error="Selecciona al menos dos objetos en el editor."; return; }
        if (selectionCount>limit) { error="Para evitar pausas, selecciona hasta 1.200 objetos."; return; }
        m_sources.reserve(selectionCount);
        m_shapes.reserve(selectionCount);
        std::vector<opt::Rect> all;
        all.reserve(selectionCount);
        std::unordered_map<std::string,unsigned> styles;
        opt::Rect total;
        auto effects=layer->m_effectManager;
        for (unsigned i=0;i<selectionCount;++i) {
            auto obj=static_cast<GameObject*>(chosen->objectAtIndex(i));
            if (!decorative(obj)) { ++unsafe; continue; }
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
            all.push_back(footprint);
            if (footprint.valid()) total=total.valid()?opt::bounds(total,footprint):footprint;
            opt::Piece piece{footprint,source,source};
            auto rect=rectangle(visual);
            auto style=record.style();
            auto worldSize=obj->getContentSize();
            if (rect && style && flatPixel(obj,effects) &&
                std::abs(rect->width()/obj->m_scaleX-worldSize.width)<.001 &&
                std::abs(rect->height()/obj->m_scaleY-worldSize.height)<.001 &&
                std::abs(opt::units(rect->left+rect->right)/2-*record.number(2))<.001 &&
                std::abs(opt::units(rect->bottom+rect->top)/2-*record.number(3))<.001) {
                auto [z,order]=preview::renderOrder({obj,{}});
                auto def=[](GJSpriteColor* p){return p?p->m_defaultColorID:0;};
                auto key=fmt::format("{}|{}|{}|{}|{}",*style,z,order,def(obj->m_baseColor),def(obj->m_detailColor));
                auto [place,fresh]=styles.try_emplace(std::move(key),static_cast<unsigned>(styles.size()+1));
                piece.style=place->second;
                piece.rect=*rect; piece.unitWidth=worldSize.width; piece.unitHeight=worldSize.height;
            }
            m_shapes.push_back(piece);
            m_sources.push_back({Ref<GameObject>(obj),std::move(record)});
        }
        if (unsafe) { error=fmt::format("Quita {} objetos de gameplay o triggers de la seleccion.",unsafe); return; }
        if (!total.valid()) { error="No se pudo calcular el area del dibujo."; return; }
        m_offset=std::ceil((total.width()+45.)/15.)*15.;
        opt::guardOverlaps(m_shapes,all);
        eligible=static_cast<unsigned>(std::count_if(m_shapes.begin(),m_shapes.end(),[](auto const& p){return p.style!=0;}));
    }
    opt::Plan plan(unsigned percent) const {
        if (!error.empty()) return {};
        return opt::shrink(m_shapes,percent);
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
        if (!layer || layer!=m_editor || !error.empty() || !plan.removed || !layer->m_editorUI) return 0;
        auto selected=layer->m_editorUI->getSelectedObjects();
        if (!selected || selected->count()!=m_sources.size()) return 0;
        for (unsigned i=0;i<selected->count();++i) {
            auto original=m_sources[i].object.data();
            if (selected->objectAtIndex(i)!=original) return 0;
            auto live=original->getSaveString(layer);
            ObjectRecord current(std::string_view(live.c_str(),live.size()));
            if (current.placed(0)!=m_sources[i].data.placed(0)) return 0;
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
