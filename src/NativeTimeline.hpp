#pragma once

#include "EditorOptimize.hpp"
#include "Timeline.hpp"
#include <Geode/binding/KeyframeAnimTriggerObject.hpp>
#include <Geode/binding/KeyframeGameObject.hpp>
#include <bitset>

namespace picker::studio {
using namespace geode::prelude;
using namespace picker::timeline;
using NativeString=decltype(std::declval<GameObject*>()->getSaveString(static_cast<GJBaseGameLayer*>(nullptr)));
inline constexpr int groupLimit=10;

inline bool member(GameObject* object,int id) {
    auto groups=reinterpret_cast<short const*>(object->m_groups);
    for (int i=0;groups && i<std::clamp<int>(object->m_groupCount,0,groupLimit);++i) if (groups[i]==id) return true;
    return false;
}
class GroupSlots {
    std::bitset<10000> used;
    int next=1,high=9999;
public:
    explicit GroupSlots(LevelEditorLayer* layer) {
        auto add=[&](int id){if(id>0 && id<10000)used.set(static_cast<std::size_t>(id));};
        auto objects=layer?layer->m_objects:nullptr;
        for (unsigned i=0;objects && i<objects->count();++i) {
            auto obj=static_cast<GameObject*>(objects->objectAtIndex(i));
            if (!obj) continue;
            auto groups=reinterpret_cast<short const*>(obj->m_groups);
            for (int k=0;groups && k<std::clamp<int>(obj->m_groupCount,0,groupLimit);++k) add(groups[k]);
            if (auto frame=typeinfo_cast<KeyframeGameObject*>(obj)) add(frame->m_keyframeGroup);
            if (auto effect=typeinfo_cast<EffectGameObject*>(obj)) {
                add(effect->m_targetGroupID); add(effect->m_centerGroupID);
                if (obj->m_objectID==3033) add(effect->m_animationID);
            }
        }
    }
    int take() {
        while (next<10000 && used.test(static_cast<std::size_t>(next))) ++next;
        if (next==10000) return 0;
        return next++;
    }
    void reserve(int id) {if(id>0 && id<10000) used.set(static_cast<std::size_t>(id));}
    int takeHigh() {
        while (high>0 && used.test(static_cast<std::size_t>(high))) --high;
        return high?high--:0;
    }
};
inline std::vector<GameObject*> selection(LevelEditorLayer* layer) {
    std::vector<GameObject*> items;
    if (!layer || !layer->m_editorUI) return items;
    auto array=layer->m_editorUI->getSelectedObjects();
    for (unsigned i=0;array && i<array->count();++i) {
        auto object=static_cast<GameObject*>(array->objectAtIndex(i));
        if (object && !object->isTrigger() && object->m_objectID!=3032 && object->m_objectID!=31) items.push_back(object);
    }
    return items;
}
inline Pose poseOf(GameObject* obj) {
    auto p=obj->getPosition();
    return {{p.x,p.y},obj->getRotationX(),obj->m_scaleX,obj->m_scaleY};
}
inline std::optional<Vec> saveOrigin(GameObject* obj,LevelEditorLayer* layer) {
    auto raw=obj->getSaveString(layer);
    editor::ObjectRecord data(std::string_view(raw.c_str(),raw.size()));
    auto x=data.number(2),y=data.number(3);
    if (!x || !y) return {};
    auto node=obj->getPosition();
    return Vec{*x-node.x,*y-node.y};
}
inline void setPose(LevelEditorLayer* layer,GameObject* obj,Pose const& pose) {
    layer->removeObjectFromSection(obj);
    obj->setPosition({float(pose.p.x),float(pose.p.y)});
    obj->setRotation(float(pose.angle));
    obj->m_scaleX=obj->m_customScaleX=float(pose.sx);
    obj->m_scaleY=obj->m_customScaleY=float(pose.sy);
    obj->setScaleX(obj->m_scaleX);
    obj->setScaleY(obj->m_scaleY);
    obj->m_isDirty=true;
    obj->setObjectRectDirty(true);
    layer->addToSection(obj);
}
struct BakeTrack {
    Track keys;
    std::vector<std::size_t> objects;
    int animation=0,target=0,parent=0;
};
struct NativePlan {
    std::vector<BakeTrack> tracks;
    unsigned count=0;
    std::string error;
};
inline NativePlan prepare(std::vector<Frame> const& frames) {
    NativePlan plan;
    if (frames.size()<2 || frames.front().poses.empty()) {
        plan.error="Captura al menos dos poses."; return plan;
    }
    auto objects=frames.front().poses.size();
    double last=-1.;
    for (auto const& frame:frames) {
        if (frame.poses.size()!=objects || !std::isfinite(frame.at) || frame.at<=last ||
            std::ranges::any_of(frame.poses,[](auto const& pose){return !valid(pose);})) {
            plan.error="Hay una pose o escala que GD no puede representar."; return plan;
        }
        last=frame.at;
    }
    auto add=[&](Track keys,std::vector<std::size_t> targets) {
        if (!moving(keys)) return;
        plan.count+=static_cast<unsigned>(keys.size()+1);
        plan.tracks.push_back({std::move(keys),std::move(targets)});
    };
    if (auto shared=sharedPath(frames)) {
        std::vector<std::size_t> group;
        for (std::size_t i=0;i<objects;++i) group.push_back(i);
        add(std::move(*shared),std::move(group));
    } else {
        for (std::size_t i=0;i<objects;++i) add(objectPath(frames,i),{i});
    }
    if (plan.tracks.empty()) plan.error="Las poses son iguales; no hay nada que animar.";
    if (plan.count>1800) plan.error="Esta secuencia necesita mas de 1.800 triggers. Divide la seleccion.";
    for (auto const& track:plan.tracks) for (auto const& k:track.keys)
        if (!valid(k.pose)) { plan.error="Una escala relativa no cabe en un keyframe nativo."; return plan; }
    return plan;
}
struct Inserted { unsigned objects=0,tracks=0; std::string error; };
inline void rollback(LevelEditorLayer* layer,CCArray* created) {
    for (unsigned i=0;created && i<created->count();++i) layer->removeObject(static_cast<GameObject*>(created->objectAtIndex(i)),true);
    layer->recreateGroups();
    layer->dirtifyTriggers();
}
inline Inserted bake(LevelEditorLayer* layer,std::span<GameObject* const> actors,
    std::vector<Frame> const& frames,Vec launch,bool loop,int easing) {
    auto plan=prepare(frames);
    if (!plan.error.empty()) return {0,0,std::move(plan.error)};
    if (!layer || !layer->m_editorUI || !layer->m_objects || actors.size()!=frames.front().poses.size() ||
        !std::isfinite(launch.x) || !std::isfinite(launch.y) || std::abs(launch.x)>1999900. || std::abs(launch.y)>1999900.)
        return {0,0,"El editor o la seleccion cambiaron."};
    for (auto obj:actors) if (!obj || !layer->m_objects->containsObject(obj)) return {0,0,"Falta un objeto de la toma."};
    for (auto const& track:plan.tracks) for (auto i:track.objects) {
        int count=1+(track.objects.size()>1 && i==track.objects.front()?1:0);
        if (actors[i]->m_groupCount>groupLimit-count)
            return {0,0,"Un objeto ya tiene el maximo de grupos. Libera uno o dos y vuelve a intentar."};
    }
    auto origin=saveOrigin(actors.front(),layer);
    if (!origin) return {0,0,"No se pudo convertir la posicion al formato de Geometry Dash."};
    GroupSlots slots(layer);
    std::string data;
    for (std::size_t lane=0;lane<plan.tracks.size();++lane) {
        auto& track=plan.tracks[lane];
        track.animation=slots.take();
        track.target=slots.take();
        track.parent=track.objects.size()>1?slots.take():track.target;
        if (!track.parent || !track.animation || !track.target) return {0,0,"No quedan suficientes IDs de grupo."};
        auto const& keys=track.keys;
        for (std::size_t i=0;i<keys.size();++i) {
            auto const& k=keys[i];
            auto p=k.pose.p+*origin;
            double duration=i+1<keys.size()?keys[i+1].at-k.at:loop?keys[1].at:0.;
            auto rotation=std::fmod(k.pose.angle+360.,360.);
            data+=fmt::format("1,3032,2,{:.9g},3,{:.9g},6,{:.9g},10,{:.7g},30,{:d},51,{},57,{},71,{},373,{},374,{},376,{},379,0,128,{:.8g},129,{:.8g};",
                p.x,p.y,rotation,duration,easing,track.target,track.animation,track.parent,track.animation,i,loop && i+1==keys.size()?1:0,k.pose.sx,k.pose.sy);
        }
        auto p=launch+*origin;
        data+=fmt::format("1,3033,2,{:.9g},3,{:.9g},51,{},71,{},76,{},520,1,521,1,545,1,522,1,523,1,546,1;",
            p.x,p.y+10.*static_cast<double>(lane%12),track.target,track.parent,track.animation);
    }
    auto created=layer->createObjectsFromString(NativeString(data.c_str()),true,true);
    if (!created || created->count()!=plan.count) {
        rollback(layer,created);
        return {0,0,"GD no pudo insertar todos los triggers. No se modificaron las poses."};
    }
    unsigned seenFrames=0,seenTriggers=0;
    for (unsigned i=0;i<created->count();++i) {
        auto obj=static_cast<GameObject*>(created->objectAtIndex(i));
        if (auto key=typeinfo_cast<KeyframeGameObject*>(obj)) {
            if (key->m_keyframeGroup>0 && member(key,key->m_keyframeGroup)) ++seenFrames;
        } else if (auto play=typeinfo_cast<KeyframeAnimTriggerObject*>(obj)) {
            if (play->m_animationID>0 && play->m_targetGroupID>0) ++seenTriggers;
        }
    }
    auto undo=UndoObject::createWithArray(created,UndoCommand::Paste);
    if (!undo || seenFrames+seenTriggers!=created->count() || seenTriggers!=plan.tracks.size()) {
        rollback(layer,created);
        return {0,0,"Los triggers no conservaron sus grupos nativos. Se cancelo el cambio."};
    }
    auto ui=layer->m_editorUI;
    std::vector<std::pair<GameObject*,int>> assigned;
    auto assign=[&](GameObject* obj,int group) {
        obj->addToGroup(group);
        if (!member(obj,group)) return false;
        assigned.emplace_back(obj,group);
        return true;
    };
    auto failGroups=[&] {
        for (auto [obj,group]:assigned) obj->removeFromGroup(group);
        rollback(layer,created);
        return Inserted{0,0,"GD no pudo asignar los nuevos grupos. No se modificaron las poses."};
    };
    for (auto const& track:plan.tracks) {
        for (auto index:track.objects) if (!assign(actors[index],track.target)) return failGroups();
        if (track.parent!=track.target && !assign(actors[track.objects.front()],track.parent)) return failGroups();
    }
    auto original=CCArray::create();
    for (auto obj:actors) original->addObject(obj);
    ui->deselectAll();
    ui->selectObjects(original,true);
    ui->createUndoObject(UndoCommand::Transform,true);
    for (std::size_t i=0;i<actors.size();++i) setPose(layer,actors[i],frames.front().poses[i]);
    layer->recreateGroups();
    layer->dirtifyTriggers();
    layer->addToUndoList(undo,false);
    layer->updateKeyframeObjects();
    ui->deselectAll();
    auto playTriggers=CCArray::create();
    for (unsigned i=0;i<created->count();++i) {
        auto obj=static_cast<GameObject*>(created->objectAtIndex(i));
        if (obj->m_objectID==3033) playTriggers->addObject(obj);
    }
    if (playTriggers->count()) ui->selectObjects(playTriggers,true);
    return {plan.count,static_cast<unsigned>(plan.tracks.size()),{}};
}
inline Rect hitbox(GameObject* object) {
    auto const r=object->getObjectRect();
    return {r.getMinX(),r.getMinY(),r.getMaxX(),r.getMaxY()};
}
inline Rect combine(Rect a,Rect b) {
    return a.valid()?united(a,b):b;
}
inline Vec midpoint(Rect r) {return {(r.l+r.r)*.5,(r.b+r.t)*.5};}
inline Collider nativeRamp(GameObject* obj,Rect r) {
    auto angle=shortest(obj->getObjectRotation());
    auto quarter=static_cast<int>(std::round(angle/90.));
    double w=r.r-r.l,h=r.t-r.b;
    if (std::abs(angle-quarter*90.)<.04) {
        angle=quarter*90.;
        if (quarter%2) std::swap(w,h);
    } else {
        auto width=std::abs(obj->m_width*obj->m_spriteWidthScale*obj->m_scaleX);
        auto height=std::abs(obj->m_height*obj->m_spriteHeightScale*obj->m_scaleY);
        if (width>0.f && height>0.f) {w=width;h=height;}
    }
    return ramp(midpoint(r),w,h,angle,obj->isFlipX(),obj->isFlipY());
}
inline bool freelyRotates(GameObject* obj) {
    return obj && (obj->canRotateFree() || obj->m_canRotateFree);
}
inline PhysicalPath buildPhysics(LevelEditorLayer* layer,std::span<GameObject* const> actors,
    Physics physics,bool floor,bool solids,bool ramps,std::string& error) {
    if (!layer || !layer->m_objects || actors.empty()) return {};
    Rect body;
    for (auto obj:actors) {
        auto r=hitbox(obj);
        if (r.valid()) body=combine(body,r);
    }
    if (!body.valid()) { error="La seleccion no tiene limites utilizables."; return {}; }
    physics.rotateOnContact=physics.rotateOnContact && std::ranges::all_of(actors,freelyRotates);
    std::vector<Collider> candidates;
    if (solids || ramps) candidates.reserve(256);
    if (floor) {
        auto offs=saveOrigin(actors.front(),layer);
        if (!offs) { error="No se pudo identificar la altura del suelo."; return {}; }
        auto ground=-offs->y;
        candidates.push_back(box({-3000000.,ground-100000.,3000000.,ground}));
    }
    if (solids || ramps) {
        auto speed=std::hypot(physics.velocityX,physics.velocityY);
        auto radius=(speed+.5*std::abs(physics.gravity)*(physics.seconds+1./180.))*physics.seconds+120.;
        Rect region{body.l-radius,body.b-radius,body.r+radius,body.t+radius};
        std::unordered_set<GameObject*> moving(actors.begin(),actors.end());
        for (unsigned i=0;i<layer->m_objects->count();++i) {
            auto obj=static_cast<GameObject*>(layer->m_objects->objectAtIndex(i));
            if (!obj || moving.contains(obj) || obj->m_isNoTouch || obj->m_isPassable) continue;
            auto kind=obj->getType();
            bool slope=kind==GameObjectType::Slope && !obj->m_slopeIsHazard;
            bool block=kind==GameObjectType::Solid || kind==GameObjectType::Breakable;
            if (!(slope && ramps) && !(block && solids)) continue;
            auto r=hitbox(obj);
            if (!r.valid() || !overlap(r,region)) continue;
            if (candidates.size()>=2200) { error="Hay demasiados bloques o rampas cerca. Reduce la duracion."; return {}; }
            if (slope) candidates.push_back(nativeRamp(obj,r));
            else if (std::abs(std::remainder(obj->getObjectRotation(),90.f))>.04f) {
                auto c=midpoint(r);
                auto w=std::abs(obj->m_width*obj->m_spriteWidthScale*obj->m_scaleX)*.5;
                auto h=std::abs(obj->m_height*obj->m_spriteHeightScale*obj->m_scaleY)*.5;
                candidates.push_back(w>0 && h>0?oriented({c.x-w,c.y-h,c.x+w,c.y+h},c,obj->getObjectRotation()):box(r));
            } else candidates.push_back(box(r));
        }
    }
    auto result=simulate(body,midpoint(body),candidates,physics);
    if (result.obstructed) error="La seleccion empieza dentro de un bloque, rampa o suelo. Separa las piezas.";
    return result;
}
}
