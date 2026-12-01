#pragma once

#include "EditorPreview.hpp"
#include "SpriteShape.hpp"
#include "vendor/paim/StructureOptimizerCore.hpp"
#include <Geode/binding/UndoObject.hpp>
#include <charconv>
#include <map>
#include <numbers>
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
    std::string placed(double offset,CCPoint origin,std::optional<opt::Transform> transform={}) const {
        auto values=m_data;
        auto x=number(2);
        if (!m_valid || !x || !number(3) || !std::isfinite(*x+offset) || std::abs(*x+offset)>2000000.) return {};
        values[2]=fmt::format("{:.9g}",*x+offset);
        if (transform) {
            auto [newX,newY]=opt::savePosition(*x,*number(3),origin.x,origin.y,*transform,offset);
            if (!std::isfinite(newX) || !std::isfinite(newY) || std::abs(newX)>2000000. || std::abs(newY)>2000000. ||
                !std::isfinite(transform->sx) || !std::isfinite(transform->sy) || transform->sx<=0 || transform->sy<=0) return {};
            values[2]=fmt::format("{:.9g}",newX);
            values[3]=fmt::format("{:.9g}",newY);
            values.erase(32);
            values[128]=fmt::format("{:.9g}",transform->sx);
            values[129]=fmt::format("{:.9g}",transform->sy);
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
inline bool rightAngle(float x) { return std::isfinite(x) && std::abs(std::remainder(x,90.f))<.006f; }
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
    paimon::optimizer::OptimizationPlan m_structure;
    double m_offset=0;
    static std::optional<opt::Transform> transformFor(opt::Piece const& piece) {
        if (piece.transform) return piece.transform;
        if (!piece.merged || piece.unitWidth<=0 || piece.unitHeight<=0) return {};
        return opt::Transform{opt::units(piece.rect.left+piece.rect.right)/2,opt::units(piece.rect.bottom+piece.rect.top)/2,
            piece.rect.width()/piece.unitWidth,piece.rect.height()/piece.unitHeight};
    }
public:
    struct Commit {
        unsigned selected=0,removed=0,created=0;
    };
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
        std::vector<paimon::optimizer::ObjectRecord> records;
        records.reserve(selectionCount);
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
            if (obj->isTrigger() || obj->m_objectID==31) { ++omitted; continue; }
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
            bool solid=!obj->m_isNoTouch && !obj->m_isPassable && kind==GameObjectType::Solid;
            bool slope=!obj->m_isNoTouch && kind==GameObjectType::Slope;
            bool decoration=!solid && !slope && (obj->m_isNoTouch || obj->m_isDecoration || obj->m_isDecoration2);
            piece.hitbox=solid || slope;
            auto rect=rectangle(visual);
            paimon::optimizer::ObjectRecord recordShape;
            recordShape.index=source;
            recordShape.objectID=obj->m_objectID;
            recordShape.isSolid=solid;
            if (rect && (decoration || piece.hitbox) && opaqueMix(obj,effects) && !hasActiveGroup(obj,activeGroups)) {
                auto shape=m_atlas.inspect(obj);
                auto second=occupiedSprite(obj->m_colorSprite)?obj->m_colorSprite:nullptr;
                auto detail=second?m_atlas.inspect(second):nullptr;
                auto bits=[](auto const* p){return reinterpret_cast<std::uintptr_t>(p);};
                bool stockPixel=(obj->m_objectID>=3092 && obj->m_objectID<=3097) || obj->m_objectID==211;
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
                auto axisRect=resizable(obj);
                auto node=obj->getPosition();
                auto angle=obj->getRotationX();
                bool centerMatches=std::abs(opt::units(rect->left+rect->right)/2-node.x)<.02 &&
                    std::abs(opt::units(rect->bottom+rect->top)/2-node.y)<.02;
                bool acceptsGeometry=detailFits && !slope && axisRect &&
                    (rectangular || (decoration && shape && shape->simpleInk && !second));
                auto physical=solid?obj->getObjectRect():visual;
                auto alignedCollision=!solid || sameRect(visual,physical) || obj->m_objectID==211;
                if (solid) acceptsGeometry=acceptsGeometry && rectangular && alignedCollision;
                auto canX=(rectangular || (shape && shape->stretchX)) && (!second || (detail && (detail->rectangular || detail->stretchX)));
                auto canY=(rectangular || (shape && shape->stretchY)) && (!second || (detail && (detail->rectangular || detail->stretchY)));
                bool straight=!slope && alignedCollision && (canX || canY) && centerMatches &&
                    rightAngle(angle) && std::abs(std::remainder(angle-obj->getRotationY(),360.f))<.006f &&
                    obj->getSkewX()==0 && obj->getSkewY()==0 && std::isfinite(obj->m_scaleX) && std::isfinite(obj->m_scaleY) &&
                    obj->m_scaleX>0 && obj->m_scaleY>0 && !obj->isFlipX() && !obj->isFlipY();
                if ((acceptsGeometry || straight) && centerMatches && size.width>0 && size.height>0) {
                    auto key=fmt::format("{}|{}|{}|{}|{}",record.key(false),piece.depth,bits(shape),bits(detail),piece.hitbox);
                    piece.style=styles.try_emplace(key,static_cast<unsigned>(styles.size()+1)).first->second;
                    piece.rect=*rect;
                    if (acceptsGeometry) {
                        piece.unitWidth=rect->width()/obj->m_scaleX;
                        piece.unitHeight=rect->height()/obj->m_scaleY;
                        piece.shape=shape;
                    }
                    if (straight) {
                        using Axis=paimon::optimizer::StretchCapability;
                        auto swap=std::abs(std::sin(angle*std::numbers::pi_v<float>/180.f))>.9f;
                        recordShape.isEligible=true;
                        recordShape.x=node.x; recordShape.y=node.y;
                        recordShape.rotation=angle;
                        recordShape.baseWidth=(swap?physical.size.height:physical.size.width)/obj->m_scaleX;
                        recordShape.baseHeight=(swap?physical.size.width:physical.size.height)/obj->m_scaleY;
                        recordShape.scaleX=obj->m_scaleX;
                        recordShape.scaleY=obj->m_scaleY;
                        recordShape.stretch=canX && canY ? Axis::Uniform2D : canX ? Axis::HorizontalOnly : Axis::VerticalOnly;
                        recordShape.compatibilityKey=std::move(key);
                        if (solid) ++hitboxes;
                    }
                }
            }
            m_shapes.push_back(piece);
            m_sources.push_back({Ref<GameObject>(obj),std::move(record)});
            records.push_back(std::move(recordShape));
        }
        if (m_sources.empty()) { error="No hay objetos para copiar; los triggers se omiten."; return; }
        if (!total.valid()) { error="No se pudo calcular el area del dibujo."; return; }
        m_offset=std::ceil((total.width()+45.)/15.)*15.;
        opt::guardDrawOrder(m_shapes);
        eligible=static_cast<unsigned>(std::count_if(m_shapes.begin(),m_shapes.end(),[](auto const& p){return p.style || p.duplicate;}));
        for (std::size_t i=0;i<records.size();++i) records[i].isEligible=records[i].isEligible && m_shapes[i].style!=0;
        paimon::optimizer::OptimizerOptions options;
        options.posTolerance=.04f;
        m_structure=paimon::optimizer::planStructureOptimization(records,options);
    }
    opt::Plan plan(unsigned percent,bool visual=false) const {
        if (!error.empty()) return {};
        auto geometry=m_shapes;
        for (auto& p:geometry) if (p.unitWidth<=0 || p.unitHeight<=0) p.style=0;
        auto generic=opt::shrink(geometry,percent,visual);
        auto goal=geometry.size()*std::min(percent,100u)/100;
        if (!goal || m_structure.merges.empty()) return generic;
        std::vector<bool> folded(geometry.size(),false);
        std::vector<opt::Piece> replacement;
        std::size_t removed=0;
        for (auto const& g:m_structure.merges) {
            if (removed>=goal) break;
            if (g.sourceIndices.size()<2 || g.keeperIndex>=geometry.size() || !std::isfinite(g.newX) || !std::isfinite(g.newY) ||
                !std::isfinite(g.newScaleX) || !std::isfinite(g.newScaleY) || g.newScaleX<=0 || g.newScaleY<=0) continue;
            if (std::ranges::any_of(g.sourceIndices,[&](auto i){return i>=folded.size() || folded[i];})) continue;
            auto keeper=geometry[g.keeperIndex];
            for (auto i:g.sourceIndices) {
                folded[i]=true;
                keeper.order=std::min(keeper.order,geometry[i].order);
            }
            keeper.merged=true;
            keeper.transform=opt::Transform{g.newX,g.newY,g.newScaleX,g.newScaleY};
            replacement.push_back(keeper);
            removed+=g.sourceIndices.size()-1;
        }
        if (!removed) return generic;
        std::vector<opt::Piece> rest;
        for (std::size_t i=0;i<geometry.size();++i) if (!folded[i]) rest.push_back(geometry[i]);
        auto extra=goal>removed && !rest.empty()?static_cast<unsigned>((goal-removed)*100/rest.size()):0;
        auto combined=opt::shrink(std::move(rest),extra,visual);
        combined.removed+=removed;
        combined.pieces.insert(combined.pieces.end(),replacement.begin(),replacement.end());
        if (combined.pieces.size()>=generic.pieces.size()) return generic;
        std::stable_sort(combined.pieces.begin(),combined.pieces.end(),[](auto const& a,auto const& b){return a.order<b.order;});
        return combined;
    }
    std::vector<preview::Item> previewFor(opt::Plan const& plan,unsigned cap) const {
        std::vector<preview::Item> out;
        out.reserve(std::min<std::size_t>(cap,plan.pieces.size()));
        for (auto const& piece:plan.pieces) {
            if (out.size()>=cap) break;
            out.push_back({m_sources[piece.source].object.data(),{},transformFor(piece)});
        }
        return out;
    }
    std::optional<Commit> commit(opt::Plan const& plan,bool copy) const {
        auto layer=preview::editorLayer();
        if (!layer || layer!=m_editor || !error.empty() || plan.pieces.empty() || !layer->m_editorUI ||
            plan.pieces.size()>m_sources.size() || (!copy && plan.pieces.size()>=m_sources.size())) return {};
        auto ui=layer->m_editorUI;
        auto selected=ui->getSelectedObjects();
        if (!selected || selected->count()!=m_selected.size()) return {};
        for (unsigned i=0;i<selected->count();++i) {
            if (selected->objectAtIndex(i)!=m_selected[i].data()) return {};
        }
        for (auto const& source:m_sources) {
            auto original=source.object.data();
            auto live=original->getSaveString(layer);
            ObjectRecord current(std::string_view(live.c_str(),live.size()));
            if (!current.valid() || current.key(true)!=source.data.key(true)) return {};
        }
        auto kept=CCArray::create(),replace=CCArray::create();
        std::vector<bool> intact(m_sources.size(),false),seen(m_sources.size(),false);
        std::string data;
        unsigned expected=0;
        for (auto const& piece:plan.pieces) {
            if (piece.source>=m_sources.size() || seen[piece.source]) return {};
            seen[piece.source]=true;
            auto const& source=m_sources[piece.source];
            auto obj=source.object.data();
            if (!copy && !piece.merged) { intact[piece.source]=true; kept->addObject(obj); continue; }
            auto transform=transformFor(piece);
            if (piece.merged && !transform) return {};
            auto serialized=source.data.placed(copy?m_offset:0.,obj->getPosition(),transform);
            if (serialized.empty()) return {};
            data+=serialized;
            ++expected;
        }
        if (!copy) {
            for (std::size_t i=0;i<m_sources.size();++i) if (!intact[i]) replace->addObject(m_sources[i].object.data());
            if (replace->count()<=expected) return {};
        }
        using NativeString=decltype(std::declval<GameObject*>()->getSaveString(layer));
        auto created=expected?layer->createObjectsFromString(NativeString(data.c_str()),true,true):CCArray::create();
        auto rollback=[&] {
            if (created) for (unsigned i=0;i<created->count();++i) layer->removeObject(static_cast<GameObject*>(created->objectAtIndex(i)),true);
            layer->recreateGroups();
            layer->dirtifyTriggers();
        };
        if (!created || created->count()!=expected) { rollback(); return {}; }
        auto undoRemove=replace->count()?UndoObject::createWithArray(replace,UndoCommand::DeleteMulti):nullptr;
        auto undoCreate=expected?UndoObject::createWithArray(created,UndoCommand::Paste):nullptr;
        if ((replace->count() && !undoRemove) || (expected && !undoCreate)) { rollback(); return {}; }
        ui->deselectAll();
        if (undoRemove) layer->addToUndoList(undoRemove,false);
        if (undoCreate) layer->addToUndoList(undoCreate,false);
        for (unsigned i=0;i<replace->count();++i) layer->removeObject(static_cast<GameObject*>(replace->objectAtIndex(i)),true);
        layer->updateObjectColors(created);
        layer->recreateGroups();
        layer->dirtifyTriggers();
        kept->addObjectsFromArray(created);
        if (!copy && omitted) {
            for (auto const& item:m_selected) if (item->isTrigger() || item->m_objectID==31) kept->addObject(item.data());
        }
        ui->selectObjects(kept,true);
        ui->updateEditColorButton();
        return Commit{kept->count(),replace->count(),expected};
    }
};
}
