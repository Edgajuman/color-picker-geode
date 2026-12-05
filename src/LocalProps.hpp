#pragma once

#include "NativeTimeline.hpp"
#include "LocalMedia.hpp"
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <filesystem>
#include <fstream>

namespace picker::props {
using namespace geode::prelude;
using studio::NativeString;
enum class Kind : unsigned { Decoration,Solid,Hazard,Music };
inline char const* name(Kind k) {
    switch (k) {
        case Kind::Solid:return "Solido";
        case Kind::Hazard:return "Peligro";
        case Kind::Music:return "Musical";
        default:return "Decoracion";
    }
}
inline int carrier(Kind kind) {
    if (kind==Kind::Solid) return 1;
    if (kind==Kind::Hazard) return 667;
    return 3092;
}
inline bool validFileId(std::string_view id) {
    return id.size()==24 && std::ranges::all_of(id,[](char c){return (c>='0' && c<='9') || (c>='a' && c<='f');});
}
inline bool fitsImage(Bytes const& bytes) {
    if (bytes.size()<24 || bytes.size()>byteLimit) return false;
    if (gifHeader(bytes)) {auto [w,h]=gifDimensions(bytes);return dimensionsOK(w,h);}
    if (bytes[0]==0x89 && bytes[1]=='P' && bytes[2]=='N' && bytes[3]=='G' &&
        bytes[12]=='I' && bytes[13]=='H' && bytes[14]=='D' && bytes[15]=='R') {
        auto number=[&](std::size_t i) { return (unsigned(bytes[i])<<24)|(unsigned(bytes[i+1])<<16)|
            (unsigned(bytes[i+2])<<8)|unsigned(bytes[i+3]); };
        return dimensionsOK(number(16),number(20));
    }
    if (bytes[0]!=0xff || bytes[1]!=0xd8) return false;
    for (std::size_t i=2;i+5<bytes.size();) {
        if (bytes[i++]!=0xff) return false;
        while (i<bytes.size() && bytes[i]==0xff) ++i;
        if (i+3>=bytes.size()) return false;
        auto type=bytes[i++];
        auto span=static_cast<std::size_t>(bytes[i])*256+bytes[i+1];
        if (type==0xda || type==0xd9 || span<2 || span>bytes.size()-i) return false;
        if (type>=0xc0 && type<=0xcf && type!=0xc4 && type!=0xc8 && type!=0xcc)
            return span>=8 && dimensionsOK(unsigned(bytes[i+5])*256+bytes[i+6],unsigned(bytes[i+3])*256+bytes[i+4]);
        i+=span;
    }
    return false;
}
inline Bytes read(std::filesystem::path const& path) {
    std::ifstream stream(path,std::ios::binary|std::ios::ate);
    if (!stream) return {};
    auto length=stream.tellg();
    if (length<24 || static_cast<std::uint64_t>(length)>byteLimit) return {};
    Bytes bytes(static_cast<std::size_t>(length));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())) || !fitsImage(bytes))
        return {};
    return bytes;
}
struct Preset {
    std::string id,label;
    Kind kind=Kind::Decoration;
    double width=60,height=60,hitWidth=30,hitHeight=30,pulse=.35;
};
struct Placement {
    Preset art;
    std::string level;
    int a=0,b=0,key=0;
    double sx=1,sy=1;
    bool portable=false;
};
class Library {
    static constexpr auto field="local-prop-library-v1";
    std::vector<Preset> presets;
    std::vector<Placement> placements;
    std::unordered_map<std::string,std::weak_ptr<Media>> loaded;
    static double setting(matjson::Value const& row,char const* key,double fallback,double min,double max) {
        auto val=row.get<double>(key).unwrapOr(fallback);
        return std::isfinite(val)?std::clamp(val,min,max):fallback;
    }
    static std::string get(matjson::Value const& row,char const* tag) {return row.get<std::string>(tag).unwrapOrDefault();}
    static std::filesystem::path folder() {
        return std::filesystem::path(Mod::get()->getSaveDir().native())/"local-art";
    }
    static std::filesystem::path file(std::string_view id) {return folder()/(std::string(id)+".img");}
    Library() {
        auto raw=Mod::get()->getSavedValue<std::string>(field,"");
        auto parsed=matjson::parse(raw).unwrapOrDefault();
        auto each=[&](char const* key,auto visitor) {
            auto value=parsed.get(key);
            if (!value.isOk()) return;
            auto array=value.unwrap().asArray();
            if (array.isOk()) for (auto const& row:array.unwrap()) if (!visitor(row)) break;
        };
        each("assets",[&](matjson::Value const& row) {
            if (presets.size()>=40) return false;
            auto id=get(row,"id");
            if (!validFileId(id) || lookup(id)) return true;
            Preset p;
            p.id=id; p.label=get(row,"name").substr(0,48);
            p.kind=static_cast<Kind>(std::clamp(row.get<int>("kind").unwrapOrDefault(),0,3));
            p.width=setting(row,"w",60,4,480); p.height=setting(row,"h",60,4,480);
            p.hitWidth=setting(row,"hitW",30,3,240); p.hitHeight=setting(row,"hitH",30,3,240);
            p.pulse=setting(row,"pulse",.35,0,1.5);
            presets.push_back(std::move(p));
            return true;
        });
        each("placed",[&](matjson::Value const& row) {
            if (placements.size()>=1000) return false;
            auto id=get(row,"id");
            auto preset=lookup(id);
            if (!validFileId(id) || !preset) return true;
            Placement p;
            p.art=*preset;p.level=get(row,"level").substr(0,96);
            p.a=row.get<int>("a").unwrapOrDefault();p.b=row.get<int>("b").unwrapOrDefault();p.key=row.get<int>("key").unwrapOrDefault();
            p.sx=setting(row,"sx",1,.025,30);p.sy=setting(row,"sy",1,.025,30);
            p.portable=row.get<bool>("global").unwrapOr(false);
            auto kind=p.key==1?Kind::Solid:p.key==667?Kind::Hazard:p.art.kind==Kind::Music?Kind::Music:Kind::Decoration;
            p.art.kind=static_cast<Kind>(std::clamp(row.get<int>("kind").unwrapOr(static_cast<int>(kind)),0,3));
            p.art.width=setting(row,"w",p.art.width,4,480);p.art.height=setting(row,"h",p.art.height,4,480);
            p.art.pulse=setting(row,"pulse",p.art.pulse,0,1.5);
            if (p.a>0 && p.a<10000 && p.b>0 && p.b<10000 && p.a!=p.b && (p.key==1 || p.key==667 || p.key==3092))
                placements.push_back(std::move(p));
            return true;
        });
    }
public:
    static Library& get() { static Library value; return value; }
    auto const& assets() const { return presets; }
    auto const& bindings() const { return placements; }
    Preset const* lookup(std::string_view id) const {
        auto it=std::ranges::find(presets,id,[](auto const& p){return std::string_view(p.id);});
        return it==presets.end()?nullptr:&*it;
    }
    void save() {
        std::vector<matjson::Value> assets,placed;
        for (auto const& p:presets) {
            auto row=matjson::Value::object();
            row["id"]=p.id;row["name"]=p.label;row["kind"]=static_cast<int>(p.kind);
            row["w"]=p.width;row["h"]=p.height;row["hitW"]=p.hitWidth;row["hitH"]=p.hitHeight;row["pulse"]=p.pulse;
            assets.push_back(std::move(row));
        }
        for (auto const& p:placements) {
            auto row=matjson::Value::object();
            row["id"]=p.art.id;row["level"]=p.level;row["a"]=p.a;row["b"]=p.b;row["key"]=p.key;row["sx"]=p.sx;row["sy"]=p.sy;
            row["global"]=p.portable;row["kind"]=static_cast<int>(p.art.kind);
            row["w"]=p.art.width;row["h"]=p.art.height;row["pulse"]=p.art.pulse;
            placed.push_back(std::move(row));
        }
        auto data=matjson::Value::object();
        data["assets"]=std::move(assets);data["placed"]=std::move(placed);
        Mod::get()->setSavedValue<std::string>(field,data.dump());
        if (Mod::get()->saveData().isErr()) log::warn("Editor Tools could not save the local art library to disk.");
    }
    void update(Preset preset) {
        auto it=std::ranges::find(presets,preset.id,&Preset::id);
        if (it==presets.end()) return;
        *it=std::move(preset);
        save();
    }
    std::string import(std::filesystem::path const& source,std::string& error,std::shared_ptr<Media>& preview) {
        if (presets.size()>=40) {error="La biblioteca admite hasta 40 imagenes.";return {};}
        auto bytes=read(source);
        preview=media::decode(bytes);
        if (!preview) {error="Elige PNG, JPG o GIF valido: maximo 2048x2048, 5 MB y 180 cuadros.";return {};}
        auto texture=preview->at();
        auto seed=std::chrono::steady_clock::now().time_since_epoch().count();
        auto id=fmt::format("{:016x}{:08x}",static_cast<std::uint64_t>(seed),static_cast<unsigned>(presets.size()+1));
        std::error_code ec;
        std::filesystem::create_directories(folder(),ec);
        if (ec) { error="No se pudo abrir la carpeta local del mod.";return {}; }
        auto dest=file(id);
        if (std::filesystem::exists(dest,ec) || ec) {error="Reintenta importar la imagen.";return {};}
        std::ofstream output(dest,std::ios::binary);
        output.write(reinterpret_cast<char const*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output) {
            std::filesystem::remove(dest,ec);
            error="No se pudo guardar la copia de la imagen.";
            return {};
        }
        Preset p;
        p.id=id;
        auto label=source.stem().u8string();
        p.label.assign(label.begin(),label.end());
        p.label=p.label.substr(0,48);
        auto w=texture->getContentSize().width,h=texture->getContentSize().height;
        if (w>0 && h>0) {p.width=std::max(4.f,60*w/std::max(w,h));p.height=std::max(4.f,60*h/std::max(w,h));}
        presets.push_back(std::move(p));
        loaded[id]=preview;
        save();
        return id;
    }
    std::shared_ptr<Media> spriteMedia(std::string_view id) {
        if (!validFileId(id)) return {};
        auto key=std::string(id);
        if (auto found=loaded.find(key);found!=loaded.end()) if (auto asset=found->second.lock()) return asset;
        auto bytes=read(file(id));
        auto asset=media::decode(bytes);
        if (asset) loaded[key]=asset;
        return asset;
    }
    bool place(LevelEditorLayer* layer,Preset preset,std::string& error);
};
inline std::string levelName(GJBaseGameLayer* layer) {
    return layer && layer->m_level?std::string(layer->m_level->m_levelName.c_str()).substr(0,96):std::string();
}
inline bool localScene(GJBaseGameLayer* layer) {
    return layer && layer->m_level && (layer->m_isEditor || layer->m_level->m_levelType==GJLevelType::Editor);
}
class Overlay final : public CCNode {
    struct Sprite {
        GameObject* key=nullptr;
        WeakRef<GameObject> actor;
        CCSprite* art=nullptr;
        Preset preset;
        std::shared_ptr<Media> media;
        double sx=1,sy=1;
    };
    GJBaseGameLayer* m_game=nullptr;
    std::vector<Sprite> m_items;
    bool m_meter=false,m_isMusical=false;
    float m_level=0.;
    double m_elapsed=0.;

    void releaseMeter() {
        if (!std::exchange(m_meter,false)) return;
        if (auto fmod=FMODAudioEngine::sharedEngine()) fmod->disableMetering();
    }
    void tick(float dt) {
        m_elapsed+=std::clamp<double>(dt,0.,.15)*1000.;
        float value=0.f;
        if (auto audio=m_isMusical?FMODAudioEngine::sharedEngine():nullptr;audio && audio->isMusicPlaying(0)) {
            auto raw=audio->getMeteringValue();
            if (std::isfinite(raw)) value=std::clamp(raw,0.f,1.f);
        }
        m_level=std::lerp(m_level,value,std::clamp(dt*(value>m_level?14.f:5.f),0.f,1.f));
        for (auto it=m_items.begin();it!=m_items.end();) {
            auto obj=it->actor.lock();
            if (!obj.data()) { it->art->removeFromParent();it=m_items.erase(it);continue; }
            auto node=it->art;
            if (auto frame=it->media->at(m_elapsed);frame!=node->getTexture()) node->setTexture(frame);
            auto size=node->getContentSize();
            auto p=obj->getPosition();
            auto parent=obj->getParent();
            if (parent && parent!=m_game->m_objectLayer) p=convertToNodeSpace(parent->convertToWorldSpace(p));
            node->setPosition(p);
            node->setRotationX(obj->getRotationX());node->setRotationY(obj->getRotationY());
            node->setFlipX(obj->isFlipX());node->setFlipY(obj->isFlipY());
            auto pulse=it->preset.kind==Kind::Music?1.+m_level*it->preset.pulse:1.;
            auto x=std::clamp(std::abs(obj->getScaleX())/it->sx,.025,20.);
            auto y=std::clamp(std::abs(obj->getScaleY())/it->sy,.025,20.);
            node->setScaleX(float(pulse*x*it->preset.width/std::max(1.f,size.width)));
            node->setScaleY(float(pulse*y*it->preset.height/std::max(1.f,size.height)));
            ++it;
        }
        if (m_items.empty()) {releaseMeter();unschedule(schedule_selector(Overlay::tick));}
    }
    void deferred(float) {rebuild();}
    void queue() {
        unschedule(schedule_selector(Overlay::deferred));
        scheduleOnce(schedule_selector(Overlay::deferred),.06f);
    }
    static Overlay* get(GJBaseGameLayer* game) {
        if (!game || !game->m_objectLayer) return nullptr;
        return static_cast<Overlay*>(game->m_objectLayer->getChildByID("akiomae.color-picker/local-art"));
    }
public:
    void rebuild() {
        std::unordered_map<std::string,std::shared_ptr<Media>> textures;
        for (auto const& item:m_items) textures.try_emplace(item.preset.id,item.media);
        removeAllChildren();
        m_items.clear();
        releaseMeter();m_isMusical=false;
        unschedule(schedule_selector(Overlay::tick));
        if (!localScene(m_game) || !m_game->m_objects) return;
        auto level=levelName(m_game);
        auto& library=Library::get();
        std::unordered_map<int,std::vector<Placement const*>> groups;
        for (auto const& bind:library.bindings()) groups[bind.a].push_back(&bind);
        if (groups.empty()) return;
        bool musical=false;
        for (unsigned i=0;i<m_game->m_objects->count();++i) {
            auto obj=static_cast<GameObject*>(m_game->m_objects->objectAtIndex(i));
            if (!obj || !obj->m_groups || obj->m_groupCount<2) continue;
            auto ids=reinterpret_cast<short const*>(obj->m_groups);
            Placement const* selected=nullptr;
            int priority=0;
            bool ambiguous=false;
            for (int j=0;j<std::clamp<int>(obj->m_groupCount,0,studio::groupLimit);++j) {
                auto it=groups.find(ids[j]);
                if (it==groups.end()) continue;
                for (auto candidate:it->second) if (candidate->key==obj->m_objectID && studio::member(obj,candidate->b)) {
                    auto score=candidate->portable?3:candidate->level==level?2:obj->m_isHide?1:0;
                    if (!score) continue;
                    if (score>priority) {selected=candidate;priority=score;ambiguous=false;}
                    else if (score==priority && score==1 && selected->art.id!=candidate->art.id) ambiguous=true;
                    else if (score==priority && score==2) selected=candidate;
                }
            }
            if (!selected || ambiguous) continue;
            auto const& preset=selected->art;
            auto [it,inserted]=textures.try_emplace(preset.id);
            if (inserted) it->second=library.spriteMedia(preset.id);
            auto asset=it->second;
            if (!asset) continue;
            auto art=CCSprite::createWithTexture(asset->at(m_elapsed));
            if (!art) continue;
            m_items.push_back({obj,WeakRef<GameObject>(obj),art,preset,std::move(asset),selected->sx,selected->sy});
            auto [z,order]=preview::renderOrder({obj,{}});
            addChild(art,std::clamp(z*1000+order,-100000,100000));
            musical=musical || preset.kind==Kind::Music;
        }
        m_isMusical=musical;
        if (musical) if (auto audio=FMODAudioEngine::sharedEngine();audio && !audio->m_metering) {
            audio->enableMetering();m_meter=true;
        }
        if (!m_items.empty()) {tick(0);schedule(schedule_selector(Overlay::tick),1.f/40.f);}
    }
    static void sync(GJBaseGameLayer* game) {
        if (!localScene(game) || !game->m_objectLayer) return;
        if (auto existing=get(game)) {existing->rebuild();return;}
        auto node=new Overlay;
        if (!node->init()) {delete node;return;}
        node->m_game=game;
        node->setID("akiomae.color-picker/local-art");
        game->m_objectLayer->addChild(node,160);
        node->release();
        node->rebuild();
        node->queue();
    }
    static void changed(GJBaseGameLayer* game) {if (auto overlay=get(game)) overlay->queue();}
    static void deleted(GJBaseGameLayer* game,GameObject* obj) {
        if (auto overlay=get(game)) std::erase_if(overlay->m_items,[&](auto const& item) {
            if (item.key!=obj) return false;
            item.art->removeFromParent();
            return true;
        });
    }
    void onExit() override { releaseMeter();CCNode::onExit(); }
};
inline bool Library::place(LevelEditorLayer* layer,Preset preset,std::string& error) {
    if (!layer || !layer->m_editorUI || !layer->m_level || !layer->m_objectLayer ||
        layer->m_playbackMode!=PlaybackMode::Not || !localScene(layer)) {
        error="La biblioteca se coloca en el editor de un nivel local.";return false;
    }
    if (placements.size()>=1000) {error="Limite local de objetos alcanzado.";return false;}
    auto asset=spriteMedia(preset.id);
    if (!asset) {error="La imagen ya no esta disponible.";return false;}
    auto viewport=CCDirector::sharedDirector()->getWinSize();
    auto origin=layer->m_objectLayer->convertToNodeSpace({viewport.width/2,viewport.height*.56f});
    studio::GroupSlots slots(layer);
    for (auto const& placement:placements) {slots.reserve(placement.a);slots.reserve(placement.b);}
    int a=slots.takeHigh(),b=slots.takeHigh();
    if (!a || !b) {error="No hay IDs libres para identificar el objeto local.";return false;}
    auto obj=layer->createObject(carrier(preset.kind),origin,true);
    if (!obj) {error="GD no pudo colocar el objeto nativo.";return false;}
    auto fail=[&] {layer->removeObject(obj,true);error="No se pudo asignar la hitbox nativa.";return false;};
    if ((preset.kind==Kind::Solid && obj->getType()!=GameObjectType::Solid) ||
        (preset.kind==Kind::Hazard && obj->getType()!=GameObjectType::Hazard)) return fail();
    auto undoArr=CCArray::createWithObject(obj);
    auto r=obj->getObjectRect();
    bool physical=preset.kind==Kind::Solid || preset.kind==Kind::Hazard;
    auto width=r.size.width>0?r.size.width:30.f,height=r.size.height>0?r.size.height:30.f;
    double sx=std::clamp((physical?preset.hitWidth:preset.width)/width,.025,30.);
    double sy=std::clamp((physical?preset.hitHeight:preset.height)/height,.025,30.);
    studio::setPose(layer,obj,{{origin.x,origin.y},0,sx,sy});
    obj->m_isHide=true;
    if (!physical) obj->m_isNoTouch=true;
    obj->addToGroup(a);
    obj->addToGroup(b);
    if (!studio::member(obj,a) || !studio::member(obj,b)) return fail();
    obj->m_isDirty=true;
    auto undo=UndoObject::createWithArray(undoArr,UndoCommand::Paste);
    if (!undo) return fail();
    placements.push_back({std::move(preset),levelName(layer),a,b,obj->m_objectID,sx,sy,true});
    save();
    layer->recreateGroups();
    layer->dirtifyTriggers();
    layer->addToUndoList(undo,false);
    layer->m_editorUI->deselectAll();
    layer->m_editorUI->selectObjects(undoArr,true);
    Overlay::sync(layer);
    return true;
}
}
