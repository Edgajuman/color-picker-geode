#pragma once

#include "NativeTimeline.hpp"

namespace picker::studio {
class Recorder final : public CCNode {
    struct Ghost { CCNode* node=nullptr; float sx=1,sy=1; };
    EditorUI* m_ui=nullptr;
    std::vector<WeakRef<GameObject>> m_actors;
    Ref<CCDrawNode> m_path;
    Ref<CCNode> m_ghostLayer;
    std::vector<Ghost> m_ghosts;
    double m_playhead=0.;
    bool m_playing=false;

    void paint() {
        if (!m_path.data()) return;
        m_path->clear();
        auto base=ccc4f(.76f,.60f,1.f,.9f);
        auto end=ccc4f(.50f,1.f,.8f,1.f);
        auto shade=ccc4f(.09f,.07f,.15f,.95f);
        Vec previous {};
        for (std::size_t i=0;i<frames.size();++i) {
            auto point=center(frames[i].poses);
            CCPoint p{float(point.x),float(point.y)};
            if (i) {
                m_path->drawSegment({float(previous.x),float(previous.y)},p,1.65f,shade);
                m_path->drawSegment({float(previous.x),float(previous.y)},p,.76f,base);
            }
            m_path->drawDot(p,5.8f,shade);
            m_path->drawDot(p,4.f,i+1==frames.size()?end:base);
            previous=point;
        }
    }
    bool mount() {
        auto editor=layer();
        if (!editor || !editor->m_objectLayer) return false;
        if (!m_path.data()) {
            m_path=CCDrawNode::create();
            m_path->setID("akiomae.color-picker/timeline-markers");
            editor->m_objectLayer->addChild(m_path.data(),200);
        }
        return true;
    }
    void stopGhosts() {
        m_playing=false;
        m_ghosts.clear();
        if (m_ghostLayer.data()) m_ghostLayer->removeFromParent();
        m_ghostLayer=nullptr;
        unschedule(schedule_selector(Recorder::tick));
    }
    void tick(float dt) {
        if (!m_playing || !layer() || layer()->m_playbackMode==PlaybackMode::Playing || frames.size()<2) { stopGhosts(); return; }
        m_playhead+=std::clamp<double>(dt,0.,.15);
        auto last=frames.back().at;
        auto closingTime=loop?frames[1].at:0.;
        auto it=std::upper_bound(frames.begin(),frames.end(),m_playhead,[](double t,Frame const& f){return t<f.at;});
        auto const& a=it==frames.begin()?frames.front():*(it-1);
        auto const& b=it==frames.end()?(loop?frames.front():frames.back()):*it;
        double end=it==frames.end()?last+closingTime:b.at;
        auto blend=end>a.at?std::clamp((m_playhead-a.at)/(end-a.at),0.,1.):0.;
        if (easing==1) blend=blend*blend*(3.-2.*blend);
        for (std::size_t i=0;i<m_ghosts.size();++i) {
            auto const& ghost=m_ghosts[i];
            if (!ghost.node) continue;
            auto pose=mix(a.poses[i],b.poses[i],blend);
            ghost.node->setPosition({float(pose.p.x),float(pose.p.y)});
            ghost.node->setRotation(float(pose.angle));
            ghost.node->setScaleX(ghost.sx*float(pose.sx));
            ghost.node->setScaleY(ghost.sy*float(pose.sy));
        }
        if (m_playhead>last+closingTime+.7) stopGhosts();
    }
public:
    static constexpr unsigned frameLimit=150,actorLimit=350;
    std::vector<Frame> frames;
    std::string status;
    double step=.45;
    bool loop=false,physical=false;
    int easing=0;
    static Recorder* install(EditorUI* ui) {
        auto node=new Recorder;
        if (!node->init()) {delete node;return nullptr;}
        node->m_ui=ui;
        node->setID("akiomae.color-picker/recorder");
        ui->addChild(node);
        node->release();
        return node;
    }
    LevelEditorLayer* layer() const { return m_ui?m_ui->m_editorLayer:nullptr; }
    static Recorder* from(LevelEditorLayer* layer) {
        auto ui=layer?layer->m_editorUI:nullptr;
        return ui?static_cast<Recorder*>(ui->getChildByID("akiomae.color-picker/recorder")):nullptr;
    }
    static Recorder* current() {return from(LevelEditorLayer::get());}
    bool active() const { return !frames.empty(); }
    bool playing() const { return m_playing; }
    unsigned objects() const { return static_cast<unsigned>(m_actors.size()); }
    std::vector<Ref<GameObject>> locked() const {
        std::vector<Ref<GameObject>> out;
        auto editor=layer();
        if (!editor || !editor->m_objects) return out;
        for (auto const& ref:m_actors) {
            auto obj=ref.lock();
            if (!obj.data() || !editor->m_objects->containsObject(obj.data())) return {};
            out.push_back(std::move(obj));
        }
        return out;
    }
    bool begin(bool physics=false) {
        auto editor=layer();
        auto chosen=selection(editor);
        if (!editor || editor->m_playbackMode==PlaybackMode::Playing || chosen.empty() || chosen.size()>actorLimit) {
            status="Selecciona entre 1 y 350 objetos comunes en el editor.";
            return false;
        }
        Frame first;
        for (auto obj:chosen) {
            auto pose=poseOf(obj);
            if (!valid(pose)) {status="La seleccion contiene una escala no compatible.";return false;}
            first.poses.push_back(pose);
        }
        clear();
        if (!mount()) {status="La escena del editor no esta lista.";return false;}
        physical=physics;
        for (auto obj:chosen) m_actors.emplace_back(obj);
        frames.push_back(std::move(first));
        paint();
        status="Pose inicial guardada. Mueve, rota o escala; luego captura otra.";
        return true;
    }
    bool capture() {
        if (!active()) return begin();
        if (physical) {status="Esta ruta viene del simulador. Usa Animar para grabar otra.";return false;}
        if (frames.size()>=frameLimit) {status="La secuencia ya tiene 150 poses.";return false;}
        auto items=locked();
        if (items.empty() || !layer() || layer()->m_playbackMode==PlaybackMode::Playing) {
            status="Los objetos ya no estan disponibles para capturar."; return false;
        }
        stopGhosts();
        Frame f;
        f.at=frames.back().at+step;
        for (auto const& obj:items) {
            auto pose=poseOf(obj.data());
            if (!valid(pose)) {status="Escala fuera del rango nativo.";return false;}
            f.poses.push_back(pose);
        }
        frames.push_back(std::move(f));
        paint();
        status=fmt::format("Pose {} registrada",frames.size());
        return true;
    }
    bool simulateNow(Physics physics,bool floor,bool solids,bool ramps) {
        if (!begin(true)) return false;
        auto const start=frames.front().poses;
        auto items=locked();
        std::vector<GameObject*> actors;
        for (auto const& ref:items) actors.push_back(ref.data());
        bool fixed=physics.rotateOnContact && !std::ranges::all_of(actors,freelyRotates);
        std::string error;
        auto path=buildPhysics(layer(),actors,physics,floor,solids,ramps,error);
        if (!error.empty() || !moving(path.keys) || path.keys.size()>360) {
            clear();
            if (!error.empty()) status=std::move(error);
            else if (path.keys.size()>360) status="La trayectoria necesita demasiadas poses. Reduce la duracion.";
            else status="La seleccion no se mueve. Revisa la gravedad o la velocidad inicial.";
            return false;
        }
        auto origin=path.keys.front().pose.p;
        for (std::size_t i=1;i<path.keys.size();++i) {
            auto const& key=path.keys[i];
            Frame f{start,key.at};
            for (auto& pose:f.poses) {
                pose.p=key.pose.p+rotate(pose.p-origin,key.pose.angle);
                pose.angle+=key.pose.angle;
            }
            frames.push_back(std::move(f));
        }
        easing=0;
        loop=false;
        paint();
        status=fmt::format("{} poses / {} impactos{}{}",frames.size(),path.contacts,
            path.touchedRamp?" / contacto con rampa":"",fixed?" / giro no admitido por la seleccion":"");
        return true;
    }
    bool previewAnimation() {
        if (m_playing) { stopGhosts(); return true; }
        auto items=locked();
        if (frames.size()<2 || items.empty() || !mount()) {status="Necesitas una seleccion con al menos dos poses.";return false;}
        m_ghostLayer=CCNode::create();
        layer()->m_objectLayer->addChild(m_ghostLayer.data(),201);
        auto cap=std::min<std::size_t>(items.size(),180);
        for (std::size_t i=0;i<cap;++i) {
            auto obj=items[i].data();
            auto node=preview::clone({obj,{},{}},layer()->m_effectManager);
            auto p=poseOf(obj);
            if (!node || !valid(p)) {m_ghosts.push_back({});continue;}
            m_ghosts.push_back({node,node->getScaleX()/float(p.sx),node->getScaleY()/float(p.sy)});
            m_ghostLayer->addChild(node,int(i));
        }
        m_playhead=0;
        m_playing=true;
        tick(0);
        schedule(schedule_selector(Recorder::tick),1.f/45.f);
        return true;
    }
    void removeLast() {
        if (frames.size()>1 && !physical) {stopGhosts(); frames.pop_back(); paint();status="Ultima pose retirada.";}
    }
    void replaceLength(std::size_t index,double seconds) {
        if (!index || index>=frames.size() || physical) return;
        seconds=std::clamp(seconds,.025,20.);
        double change=seconds-(frames[index].at-frames[index-1].at);
        for (std::size_t i=index;i<frames.size();++i) frames[i].at+=change;
    }
    Inserted publish(double offset) {
        stopGhosts();
        auto items=locked();
        if (items.empty() || frames.empty()) return {0,0,"Los objetos de la toma ya no existen."};
        std::vector<GameObject*> actors;
        for (auto const& item:items) actors.push_back(item.data());
        auto spawn=center(frames.front().poses);
        spawn.x=std::max(15.,spawn.x+offset);
        spawn.y=std::min(1990000.,spawn.y+60.);
        auto result=bake(layer(),actors,frames,spawn,loop,easing);
        if (result.error.empty()) clear();
        return result;
    }
    void clear() {
        stopGhosts();
        if (m_path.data()) m_path->removeFromParent();
        m_path=nullptr;
        m_actors.clear(); frames.clear(); status.clear();
        physical=false;
    }
    void onExit() override { clear(); CCNode::onExit(); }
};
}
