#pragma once

#include "ColorMath.hpp"
#include <Geode/binding/ColorAction.hpp>
#include <Geode/binding/ColorActionSprite.hpp>
#include <Geode/binding/EditorUI.hpp>
#include <Geode/binding/EffectGameObject.hpp>
#include <Geode/binding/GJEffectManager.hpp>
#include <Geode/binding/GJSpriteColor.hpp>
#include <Geode/binding/GameToolbox.hpp>
#include <Geode/binding/LevelEditorLayer.hpp>
#include <Geode/binding/LevelSettingsObject.hpp>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace picker::editor {
using namespace geode::prelude;

enum class Part { Base, Detail };
enum class Mode { Channel, HSV };
inline ccColor3B native(RGB rgb) { return {rgb.r,rgb.g,rgb.b}; }
inline RGB rgb(ccColor3B color) { return {color.r,color.g,color.b}; }
inline ccHSVValue native(Delta hsv) { return cchsv(hsv.h,hsv.s,hsv.v,hsv.addS,hsv.addV); }

struct ObjectColor {
    int id=0;
    ccHSVValue hsv=cchsv(0,1,1,false,false);
    explicit ObjectColor(GJSpriteColor* sprite) : id(sprite->m_colorID),hsv(sprite->m_hsv) {}
    void restore(GJSpriteColor* sprite) const { sprite->m_colorID=id; sprite->m_hsv=hsv; }
    bool operator==(ObjectColor const& o) const {
        return id==o.id && hsv.h==o.hsv.h && hsv.s==o.hsv.s && hsv.v==o.hsv.v &&
            hsv.absoluteSaturation==o.hsv.absoluteSaturation && hsv.absoluteBrightness==o.hsv.absoluteBrightness;
    }
};
struct Outcome {
    unsigned changed=0,skipped=0,approximate=0;
    int channel=0;
    const char* failure=nullptr;
};

inline GJSpriteColor* spriteFor(GameObject* object,Part part) {
    if (!object || object->isTrigger()) return nullptr;
    auto sprite=part==Part::Base?object->m_baseColor:object->m_detailColor;
    return sprite && sprite->m_defaultColorID!=0 ? sprite : nullptr;
}
inline void reserveActions(ChannelSet& used,GJEffectManager* manager) {
    if (!manager) return;
    auto actions=manager->getAllColorActions();
    if (!actions) return;
    for (unsigned i=0;i<actions->count();++i) {
        auto action=static_cast<ColorAction*>(actions->objectAtIndex(i));
        if (action) { reserve(used,action->m_colorID); reserve(used,action->m_copyID); }
    }
}
inline int newChannel(LevelEditorLayer* layer) {
    ChannelSet used;
    reserveActions(used,layer->m_effectManager);
    reserveActions(used,layer->m_levelSettings->m_effectManager);
    auto objects=layer->m_objects;
    if (objects) for (unsigned i=0;i<objects->count();++i) {
        auto object=static_cast<GameObject*>(objects->objectAtIndex(i));
        if (!object) continue;
        for (auto color:{object->m_baseColor,object->m_detailColor}) {
            if (color) { reserve(used,color->m_colorID); reserve(used,color->m_defaultColorID); }
        }
        reserve(used,object->m_targetColor);
        if (object->isColorTrigger()) {
            if (auto trigger=typeinfo_cast<EffectGameObject*>(object)) {
                reserve(used,trigger->getTargetColorIndex());
                reserve(used,trigger->m_copyColorID);
            }
        }
    }
    for (int i=1;i<1000;++i) {
        auto live=layer->m_effectManager->m_colorActionDict;
        auto saved=layer->m_levelSettings->m_effectManager->m_colorActionDict;
        if ((live && live->objectForKey(i)) || (saved && saved->objectForKey(i))) reserve(used,i);
    }
    return freeChannel(used,layer->getNextColorChannel());
}
inline void installColor(GJEffectManager* manager,ColorAction* action,int id,RGB value) {
    action->m_color=native(value);
    action->m_currentOpacity=1.f;
    manager->setColorAction(action,id);
    if (action->m_colorSprite) manager->updateColorAction(action);
    manager->calculateBaseActiveColors();
}
inline RGB channelColor(GJEffectManager* manager,GameObject* object,Part part,int id) {
    if (id==1010) return {0,0,0};
    if (id==1012 && part==Part::Detail) return rgb(object->getActiveColorForMode(id,false));
    if (id>0 && id!=1011) {
        if (auto channel=manager->getColorSprite(id)) return rgb(channel->m_copyColor);
    }
    return {255,255,255};
}

class ColorEdit {
    struct Change { WeakRef<GameObject> obj; ObjectColor before; ObjectColor after; };
    std::vector<Change> m_undo;
    LevelEditorLayer* m_editor=nullptr;
    Part m_lastPart=Part::Base;

    static void update(LevelEditorLayer* layer,GameObject* object) {
        object->updateHSVState();
        object->saveActiveColors();
        layer->manualUpdateObjectColors(object);
    }
public:
    void clear() { m_undo.clear(); m_editor=nullptr; }
    bool canUndo(LevelEditorLayer* layer) const { return layer && layer==m_editor && !m_undo.empty(); }

    Outcome apply(EditorUI* ui,LevelEditorLayer* layer,Part part,Mode mode,RGB wanted) {
        Outcome result;
        if (!ui || !layer || !layer->m_effectManager || !layer->m_levelSettings ||
            !layer->m_levelSettings->m_effectManager) {
            result.failure="Abre el editor para aplicar el color.";
            return result;
        }
        auto selected=ui->getSelectedObjects();
        if (!selected || !selected->count()) {
            result.failure="Selecciona uno o mas objetos del editor.";
            return result;
        }
        std::vector<GameObject*> targets;
        for (unsigned i=0;i<selected->count();++i) {
            auto object=static_cast<GameObject*>(selected->objectAtIndex(i));
            if (spriteFor(object,part)) targets.push_back(object);
            else ++result.skipped;
        }
        if (targets.empty()) {
            result.failure=part==Part::Base?"La seleccion no admite color base.":"La seleccion no admite color de detalle.";
            return result;
        }
        std::vector<Change> changes;
        changes.reserve(targets.size());
        auto live=layer->m_effectManager;
        auto saved=layer->m_levelSettings->m_effectManager;
        if (mode==Mode::Channel) {
            auto id=newChannel(layer);
            if (!id) { result.failure="No quedan canales libres. Prueba el modo HSV."; return result; }
            auto definition=ColorAction::create(native(wanted),false,-1);
            auto current=live==saved ? definition : ColorAction::create(native(wanted),false,-1);
            if (!definition || !current) { result.failure="No se pudo crear el canal."; return result; }
            installColor(saved,definition,id,wanted);
            if (live!=saved) installColor(live,current,id,wanted);
            result.channel=id;
        }
        std::unordered_map<unsigned,Match> cached;
        for (auto object:targets) {
            auto sprite=spriteFor(object,part);
            auto before=ObjectColor(sprite);
            if (mode==Mode::Channel) {
                sprite->m_colorID=result.channel;
                sprite->m_hsv=native(Delta{});
            } else {
                auto base=channelColor(live,object,part,sprite->getColorMode());
                auto [entry,fresh]=cached.try_emplace(base.packed());
                if (fresh) entry->second=solve(base,wanted,[](RGB color,Delta transform) {
                    return rgb(GameToolbox::transformColor(native(color),native(transform)));
                });
                sprite->m_hsv=native(entry->second.delta);
                if (entry->second.error) ++result.approximate;
            }
            auto after=ObjectColor(sprite);
            if (!(before==after)) {
                changes.push_back({WeakRef<GameObject>(object),before,after});
                update(layer,object);
                ++result.changed;
            }
        }
        if (!changes.empty()) {
            m_undo=std::move(changes);
            m_editor=layer;
            m_lastPart=part;
            ui->updateEditColorButton();
        }
        return result;
    }
    unsigned undo(EditorUI* ui,LevelEditorLayer* layer) {
        if (!ui || !canUndo(layer) || !layer->m_objects) return 0;
        auto objects=layer->m_objects;
        std::unordered_set<GameObject*> current;
        for (unsigned i=0;i<objects->count();++i) current.insert(static_cast<GameObject*>(objects->objectAtIndex(i)));
        unsigned restored=0;
        for (auto const& change:m_undo) {
            auto held=change.obj.lock();
            auto object=held.data();
            if (!current.contains(object)) continue;
            auto sprite=spriteFor(object,m_lastPart);
            if (!sprite || !(ObjectColor(sprite)==change.after)) continue;
            change.before.restore(sprite);
            update(layer,object);
            ++restored;
        }
        clear();
        if (restored) ui->updateEditColorButton();
        return restored;
    }
};
}
