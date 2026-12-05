namespace tools_ui {
using namespace picker::studio;
using picker::props::Kind;

enum class Tool : int { Picker, Optimize, Animation, Physics, Objects };
constexpr std::array<char const*,5> names {"Color Picker","Optimizador","Keyframes","Fisicas","Objetos locales"};
constexpr std::array<char const*,5> icons {"RGB","OPT","KEY","PHY","ART"};
constexpr std::array<char const*,5> quick {"quick-colors","quick-optimize","quick-keyframes","quick-physics","quick-objects"};
constexpr std::array<unsigned,5> hues {skin::lavender,0xaabffa,skin::mint,0xf8bd90,0xf2acd6};
void open(Tool tool);

class WorkspacePopup : public ChildPopup {
protected:
    bool surface(float w,float h,char const* title,char const* sub,unsigned accent) {
        if (!prepare(w,h)) return false;
        skin::round(m_background,12,h-55,w-24,43,9,skin::panel,skin::border,.4f);
        skin::round(m_background,12,10,w-24,30,8,skin::panel,skin::border,.4f);
        label(title,24,h-29,17.f,skin::bright,true);
        label(sub,25,h-44,7.7f,accent,true);
        chip("x",w-32,h-33,22,22,menu_selector(WorkspacePopup::closeTap));
        return true;
    }
    TextInput* input(float x,float y,float w,std::string text,bool numeric=true) {
        auto field=TextInput::create(w,numeric?"0":"Nombre","chatFont.fnt");
        field->setPosition({x,y});
        field->setScale(.88f);
        field->setMaxCharCount(numeric?10:48);
        if (numeric) field->setFilter("0123456789.-");
        field->setString(text.c_str());
        m_mainLayer->addChild(field,1);
        return field;
    }
    static double number(TextInput* field,double value,double min,double max) {
        auto text=field->getString();
        double n=0;
        auto r=std::from_chars(text.data(),text.data()+text.size(),n);
        return r.ec==std::errc{} && r.ptr==text.data()+text.size() && std::isfinite(n)?std::clamp(n,min,max):value;
    }
    static void primary(Chip const& item,unsigned accent=skin::lavender) { paint(item,accent,skin::surface); }
};

class AnimationPanel final : public WorkspacePopup {
    static constexpr float W=520,H=294;
    Recorder* recorder=nullptr;
    CCLabelTTF *headline=nullptr,*status=nullptr,*duration=nullptr;
    TextInput *step=nullptr,*segment=nullptr,*startOffset=nullptr;
    Chip loop,easing,record;
    std::array<Chip,5> keyItems;
    std::size_t page=0,index=0;

    void readSettings() {
        recorder->step=number(step,recorder->step,.025,20.);
    }
    void refresh() {
        auto length=recorder->frames.size();
        if (length && index>=length) index=length-1;
        auto seconds=length?recorder->frames.back().at:0.;
        headline->setString(fmt::format("{} poses  /  {} objetos",length,recorder->objects()).c_str());
        duration->setString(fmt::format("{:.2f} s",seconds).c_str());
        bounded(status,recorder->status.empty()?"Captura una pose con F6 y vuelve al editor para mover la seleccion.":recorder->status,478);
        loop.text->setString(recorder->loop?"Ruta cerrada":"Ruta abierta");
        easing.text->setString(recorder->easing?"Suave":"Lineal");
        paint(loop,recorder->loop?0x493268:skin::button,skin::bright,recorder->loop);
        paint(easing,recorder->easing?0x493268:skin::button,skin::bright,recorder->easing!=0);
        record.text->setString(length?"Capturar pose":"Iniciar toma");
        for (std::size_t i=0;i<keyItems.size();++i) {
            auto at=page*keyItems.size()+i;
            auto& button=keyItems[i];
            button.item->setVisible(at<length);
            button.item->setEnabled(at<length);
            if (at>=length) continue;
            auto const& f=recorder->frames[at];
            auto point=center(f.poses);
            auto text=fmt::format("{:02}   {:.2f} s      ({:.0f}, {:.0f})",at+1,f.at,point.x,point.y);
            bounded(button.text,text,215);
            paint(button,at==index?0x493268:skin::button,skin::bright,at==index);
        }
    }
    void pick(CCObject* sender) {
        auto at=page*keyItems.size()+static_cast<std::size_t>(static_cast<CCNode*>(sender)->getTag());
        if (at>=recorder->frames.size()) return;
        index=at;
        segment->setString(fmt::format("{:.3f}",at?recorder->frames[at].at-recorder->frames[at-1].at:0.).c_str());
        refresh();
    }
    void prev(CCObject*) {if(page) --page;refresh();}
    void next(CCObject*) {if((page+1)*keyItems.size()<recorder->frames.size()) ++page;refresh();}
    void timing(CCObject*) {
        readSettings();
        if (recorder->physical || !index) recorder->status="Elige una pose intermedia de la grabacion para editar su duracion.";
        else {
            recorder->replaceLength(index,number(segment,recorder->step,.025,20.));
            recorder->status="Duracion actualizada.";
        }
        refresh();
    }
    void capture(CCObject*) {
        readSettings();
        if (recorder->capture()) onClose(nullptr); else refresh();
    }
    void erase(CCObject*) {recorder->removeLast(); if (page && page*keyItems.size()>=recorder->frames.size()) --page;refresh();}
    void clear(CCObject*) {recorder->clear();page=index=0;refresh();}
    void toggleLoop(CCObject*) {recorder->loop=!recorder->loop;refresh();}
    void toggleEasing(CCObject*) {recorder->easing=recorder->easing?0:1;refresh();}
    void previewRun(CCObject*) {readSettings();if (recorder->previewAnimation()) onClose(nullptr);else refresh();}
    void generate(CCObject*) {
        readSettings();
        auto out=recorder->publish(number(startOffset,-90.,-2400.,2400.));
        recorder->status=out.error.empty()?fmt::format("{} triggers nativos creados en {} secuencia(s).",out.objects,out.tracks):out.error;
        refresh();
        if (out.error.empty()) {
            auto text=fmt::format("{} triggers creados. Ctrl+Z para deshacer.",out.objects);
            onClose(nullptr);
            Notification::create(text,NotificationIcon::Success,3.f)->show();
        }
    }
    bool init(Recorder* state) {
        recorder=state;
        if (!surface(W,H,"Keyframe Studio","GRABA POSICION, ROTACION Y ESCALA   /   EXPORTACION NATIVA",skin::mint)) return false;
        skin::round(m_background,12,50,232,183,9,skin::panel,skin::border,.4f);
        skin::round(m_background,252,50,256,183,9,skin::panel,skin::border,.4f);
        headline=label("",28,218,11.f,skin::bright,true);
        duration=label("",467,217,9.2f,skin::mint);
        label("Paso de captura (s)",25,197,9.1f,skin::dim,true);
        step=input(188,196,62,fmt::format("{:.2f}",recorder->step));
        label("Arranque: desplazamiento X",25,169,8.7f,skin::dim,true);
        startOffset=input(188,167,64,"-90");
        loop=chip("",75,143,95,19,menu_selector(AnimationPanel::toggleLoop));
        easing=chip("",176,143,93,19,menu_selector(AnimationPanel::toggleEasing));
        label("Duracion hacia la pose (s)",25,121,8.6f,skin::dim,true);
        segment=input(185,120,66,fmt::format("{:.3f}",recorder->step));
        chip("Guardar duracion",76,94,103,20,menu_selector(AnimationPanel::timing));
        chip("Borrar toma",187,94,89,20,menu_selector(AnimationPanel::clear));
        record=chip("",124,66,199,24,menu_selector(AnimationPanel::capture));
        primary(record,skin::mint);
        for (std::size_t i=0;i<keyItems.size();++i) {
            auto b=chip("",380,195.f-20.f*float(i),234,18,menu_selector(AnimationPanel::pick));
            b.item->setTag(int(i));
            keyItems[i]=b;
        }
        chip("<",276,95,23,16,menu_selector(AnimationPanel::prev));
        chip("Quitar ultima",380,95,115,16,menu_selector(AnimationPanel::erase));
        chip(">",485,95,23,16,menu_selector(AnimationPanel::next));
        chip("Ver recorrido",321,66,112,23,menu_selector(AnimationPanel::previewRun));
        primary(chip("Crear triggers",437,66,111,23,menu_selector(AnimationPanel::generate)),skin::mint);
        status=label("",24,25,9.f,skin::dim,true);
        refresh();
        return true;
    }
public:
    static void open() {
        auto state=Recorder::current();
        if (!state) return;
        auto node=new AnimationPanel;
        if (!node->init(state)) {delete node;return;}
        node->autorelease();
        node->setID("akiomae.color-picker/keyframes");
        node->activate();
    }
};

class PhysicsPanel final : public WorkspacePopup {
    static constexpr float W=500,H=297;
    Recorder* recorder=nullptr;
    std::array<TextInput*,6> fields {};
    Chip floor,solid,ramps,rotation;
    CCLabelTTF* status=nullptr;
    bool hitFloor=true,hitSolid=true,hitRamps=true,spin=true;
    void refresh() {
        auto flag=[](Chip const& button,char const* title,bool on) {
            button.text->setString(fmt::format("{}: {}",title,on?"si":"no").c_str());
            paint(button,on?0x493268:skin::button,on?skin::bright:skin::dim,on);
        };
        flag(floor,"Suelo",hitFloor);flag(solid,"Bloques",hitSolid);
        flag(ramps,"Rampas",hitRamps);flag(rotation,"Giro",spin);
        bounded(status,recorder->physical && !recorder->status.empty()?recorder->status:
            "Activa Rampas para que la seleccion choque y se deslice por pendientes.",453);
    }
    void toggleFloor(CCObject*) {hitFloor=!hitFloor;refresh();}
    void toggleSolid(CCObject*) {hitSolid=!hitSolid;refresh();}
    void toggleRamps(CCObject*) {hitRamps=!hitRamps;Mod::get()->setSavedValue("physics-ramps",hitRamps);refresh();}
    void toggleSpin(CCObject*) {spin=!spin;Mod::get()->setSavedValue("physics-spin",spin);refresh();}
    void calculate(bool exportNow) {
        Physics p;
        p.gravity=number(fields[0],980,-6000,6000);
        p.velocityX=number(fields[1],0,-6000,6000);
        p.velocityY=number(fields[2],0,-6000,6000);
        p.bounce=number(fields[3],32,0,95)*.01;
        p.friction=number(fields[4],22,0,100)*.01;
        p.seconds=number(fields[5],3,.1,12);
        p.rotateOnContact=spin;
        if (!recorder->simulateNow(p,hitFloor,hitSolid,hitRamps)) {
            bounded(status,recorder->status,453);return;
        }
        if (exportNow) {
            auto out=recorder->publish(-90);
            if (!out.error.empty()) {recorder->status=std::move(out.error);refresh();return;}
            Notification::create(fmt::format("{} triggers de fisica creados.",out.objects),NotificationIcon::Success,3.f)->show();
        } else recorder->previewAnimation();
        onClose(nullptr);
    }
    void simulate(CCObject*) {calculate(false);}
    void bakePhysics(CCObject*) {calculate(true);}
    bool init(Recorder* state) {
        recorder=state;
        if (!surface(W,H,"Physics Studio","SIMULACION PRECALCULADA   /   SIN FISICA EXTRA AL PUBLICAR",hues[3])) return false;
        hitRamps=Mod::get()->getSavedValue<bool>("physics-ramps",true);
        spin=Mod::get()->getSavedValue<bool>("physics-spin",true);
        skin::round(m_background,12,45,476,191,9,skin::panel,skin::border,.4f);
        constexpr std::array titles {"Gravedad (u/s2)","Velocidad X (u/s)","Velocidad Y (u/s)","Rebote (%)","Friccion (%)","Duracion (s)"};
        constexpr std::array initial {"980","0","0","32","22","3"};
        for (std::size_t i=0;i<fields.size();++i) {
            auto col=i/3;
            float x=25.f+237.f*float(col),y=215.f-30.f*float(i%3);
            label(titles[i],x,y,9.5f,skin::dim,true);
            fields[i]=input(x+151,y,87,initial[i]);
        }
        floor=chip("",77,118,104,21,menu_selector(PhysicsPanel::toggleFloor));
        solid=chip("",192,118,104,21,menu_selector(PhysicsPanel::toggleSolid));
        ramps=chip("",307,118,104,21,menu_selector(PhysicsPanel::toggleRamps));
        rotation=chip("",422,118,104,21,menu_selector(PhysicsPanel::toggleSpin));
        label("La seleccion se mueve como un cuerpo. El giro respeta los objetos con rotacion limitada.",25,92,7.7f,skin::dim,true);
        chip("Simular / ver",101,65,145,24,menu_selector(PhysicsPanel::simulate));
        primary(chip("Generar keyframes",363,65,206,24,menu_selector(PhysicsPanel::bakePhysics)),hues[3]);
        status=label("",24,25,9.f,skin::dim,true);
        refresh();
        return true;
    }
public:
    static void open() {
        if (auto state=Recorder::current()) {
            auto node=new PhysicsPanel;
            if (!node->init(state)) {delete node;return;}
            node->autorelease();
            node->setID("akiomae.color-picker/physics");
            node->activate();
        }
    }
};

class PropsPanel final : public WorkspacePopup {
    static constexpr float W=535,H=299;
    static inline bool choosing=false;
    std::array<Chip,5> rows {};
    std::array<Chip,4> modes {};
    std::size_t page=0;
    std::string picked,statusText;
    CCLabelTTF *status=nullptr,*pages=nullptr;
    TextInput *title=nullptr,*artW=nullptr,*artH=nullptr,*hitW=nullptr,*hitH=nullptr,*pulse=nullptr;
    Chip place,savePreset;
    CCSprite* thumbnail=nullptr;
    std::shared_ptr<picker::props::Media> thumbMedia;
    double thumbClock=0.;
    Kind mode=Kind::Decoration;
    bool closed=false;

    void refresh() {
        auto const& assets=picker::props::Library::get().assets();
        auto total=std::max<std::size_t>(1,(assets.size()+rows.size()-1)/rows.size());
        page=std::min(page,total-1);
        pages->setString(fmt::format("{} / {}",page+1,total).c_str());
        for (std::size_t i=0;i<rows.size();++i) {
            auto at=page*rows.size()+i;
            auto& row=rows[i];
            row.item->setVisible(at<assets.size());
            row.item->setEnabled(at<assets.size());
            if (at>=assets.size()) continue;
            bounded(row.text,assets[at].label.empty()?"Imagen local":assets[at].label,150);
            paint(row,assets[at].id==picked?0x493268:skin::button,skin::bright,assets[at].id==picked);
        }
        for (std::size_t i=0;i<modes.size();++i) paint(modes[i],i==unsigned(mode)?0x493268:skin::button,skin::bright,i==unsigned(mode));
        auto exists=!picked.empty();
        place.item->setEnabled(exists);
        savePreset.item->setEnabled(exists);
        paint(place,exists?skin::lavender:skin::button,exists?skin::surface:skin::dim);
        for (auto field:{title,artW,artH}) field->setEnabled(exists);
        for (auto field:{hitW,hitH}) field->setEnabled(exists && (mode==Kind::Solid || mode==Kind::Hazard));
        pulse->setEnabled(exists && mode==Kind::Music);
        bounded(status,statusText.empty()?"Arte local: los demas solo reciben el objeto nativo, no la imagen.":statusText,494);
    }
    void select(std::string id) {
        if (thumbnail) {thumbnail->removeFromParent();thumbnail=nullptr;}
        unschedule(schedule_selector(PropsPanel::advanceThumb));
        auto& library=picker::props::Library::get();
        auto p=library.lookup(id);
        if (!p) {picked.clear();refresh();return;}
        picked=std::move(id);mode=p->kind;
        title->setString(p->label.c_str());
        artW->setString(fmt::format("{:.2f}",p->width).c_str());
        artH->setString(fmt::format("{:.2f}",p->height).c_str());
        hitW->setString(fmt::format("{:.2f}",p->hitWidth).c_str());
        hitH->setString(fmt::format("{:.2f}",p->hitHeight).c_str());
        pulse->setString(fmt::format("{:.0f}",100*p->pulse).c_str());
        thumbMedia=library.spriteMedia(picked);
        thumbClock=0.;
        if (thumbMedia) {
            thumbnail=CCSprite::createWithTexture(thumbMedia->at());
            if (thumbnail) {
                auto dim=thumbnail->getContentSize();
                thumbnail->setScale(54.f/std::max({dim.width,dim.height,1.f}));
                thumbnail->setPosition({231,193});
                m_mainLayer->addChild(thumbnail,2);
                if (thumbMedia->animated()) schedule(schedule_selector(PropsPanel::advanceThumb),1.f/40.f);
            }
        }
        refresh();
    }
    void advanceThumb(float dt) {
        if (!thumbnail || !thumbMedia) return;
        thumbClock+=std::clamp<double>(dt,0.,.15)*1000.;
        if (auto frame=thumbMedia->at(thumbClock);frame!=thumbnail->getTexture()) thumbnail->setTexture(frame);
    }
    std::optional<picker::props::Preset> current() {
        const auto p=picker::props::Library::get().lookup(picked);
        if (!p) return {};
        auto next=*p;
        std::string label(title->getString().c_str());
        if (!label.empty()) next.label=label.substr(0,48);
        next.kind=mode;
        next.width=number(artW,p->width,4,480);next.height=number(artH,p->height,4,480);
        next.hitWidth=number(hitW,p->hitWidth,3,240);next.hitHeight=number(hitH,p->hitHeight,3,240);
        next.pulse=number(pulse,p->pulse*100,0,150)*.01;
        return next;
    }
    void importFile(CCObject*) {
        if (choosing) return;
        using namespace geode::utils::file;
        FilePickOptions options;
        options.filters.push_back({"Imagen PNG, JPEG o GIF",{"*.png","*.jpg","*.jpeg","*.gif"}});
        choosing=true;
        async::spawn(pick(PickMode::OpenFile,std::move(options)),[self=Ref(this)](PickResult result) {
            choosing=false;
            if (self->closed || result.isErr()) return;
            auto selected=std::move(result).unwrap();
            if (!selected) return;
            auto& library=picker::props::Library::get();
            std::string error;
            std::shared_ptr<picker::props::Media> preview;
            auto id=library.import(std::filesystem::path(selected->native()),error,preview);
            if (id.empty()) {self->statusText=std::move(error);self->refresh();return;}
            self->page=(library.assets().size()-1)/self->rows.size();
            self->statusText="Imagen importada. Ajusta el tipo y el tamano antes de colocarla.";
            self->select(std::move(id));
        });
    }
    void row(CCObject* sender) {
        auto const& assets=picker::props::Library::get().assets();
        auto at=page*rows.size()+static_cast<std::size_t>(static_cast<CCNode*>(sender)->getTag());
        if (at<assets.size()) select(assets[at].id);
    }
    void prev(CCObject*) {if (page) --page;refresh();}
    void next(CCObject*) {++page;refresh();}
    void setKind(CCObject* sender) {mode=static_cast<Kind>(static_cast<CCNode*>(sender)->getTag());refresh();}
    void save(CCObject*) {
        if (auto p=current()) {
            picker::props::Library::get().update(*p);
            picker::props::Overlay::sync(picker::preview::editorLayer());
            statusText="Ajustes guardados para las proximas piezas. Las ya colocadas no cambian.";
            select(p->id);
        }
    }
    void insert(CCObject*) {
        if (auto p=current()) {
            auto& library=picker::props::Library::get();
            if (!library.place(picker::preview::editorLayer(),*p,statusText)) {refresh();return;}
            onClose(nullptr);
            Notification::create("Objeto local colocado en el centro de la vista.",NotificationIcon::Success,2.4f)->show();
        }
    }
    bool init() override {
        if (!surface(W,H,"Objetos locales","BIBLIOTECA PRIVADA   /   TEXTURAS SIN SUBIR A INTERNET",hues[4])) return false;
        skin::round(m_background,12,48,174,189,9,skin::panel,skin::border,.4f);
        skin::round(m_background,195,48,328,189,9,skin::panel,skin::border,.4f);
        primary(chip("Importar imagen / GIF",99,219,149,23,menu_selector(PropsPanel::importFile)),hues[4]);
        for (std::size_t i=0;i<rows.size();++i) {
            rows[i]=chip("",99,192.f-24.f*float(i),149,20,menu_selector(PropsPanel::row));
            rows[i].item->setTag(int(i));
        }
        chip("<",34,66,26,18,menu_selector(PropsPanel::prev));
        pages=label("",99,66,8.7f);
        chip(">",164,66,26,18,menu_selector(PropsPanel::next));
        skin::round(m_background,203,164,56,58,5,skin::button,skin::border,.5f);
        label("NOMBRE LOCAL",269,219,7.8f,skin::dim,true);
        title=input(388,194,247,"",false);
        for (std::size_t i=0;i<modes.size();++i) {
            modes[i]=chip(picker::props::name(static_cast<Kind>(i)),237.f+81.f*float(i),152,76,19,menu_selector(PropsPanel::setKind));
            modes[i].item->setTag(int(i));
        }
        label("Imagen W / H",204,125,8.6f,skin::dim,true);
        artW=input(312,125,55,"60");artH=input(369,125,55,"60");
        label("Hitbox W / H",204,98,8.6f,skin::dim,true);
        hitW=input(312,98,55,"30");hitH=input(369,98,55,"30");
        label("Pulso %",464,124,8.6f);
        pulse=input(465,99,68,"35");
        savePreset=chip("Guardar ajustes",289,65,157,21,menu_selector(PropsPanel::save));
        place=chip("Colocar objeto",448,65,139,21,menu_selector(PropsPanel::insert));
        status=label("",24,25,8.9f,skin::dim,true);
        auto const& list=picker::props::Library::get().assets();
        if (!list.empty()) select(list.front().id);else refresh();
        return true;
    }
    void onExit() override {closed=true;WorkspacePopup::onExit();}
public:
    static void open() {
        auto node=new PropsPanel;
        if (!node->init()) {delete node;return;}
        node->autorelease();
        node->setID("akiomae.color-picker/props");
        node->activate();
    }
};

class Hub final : public WorkspacePopup {
    std::array<Chip,5> pinned {};
    void refresh() {
        for (std::size_t i=0;i<pinned.size();++i) {
            auto flag=Mod::get()->getSettingValue<bool>(quick[i]);
            pinned[i].text->setString(flag?"Fijado":"Fijar");
            paint(pinned[i],flag?0x493268:skin::button,skin::bright,flag);
        }
    }
    void choose(CCObject* sender) {
        auto index=static_cast<CCNode*>(sender)->getTag();
        onClose(nullptr);
        openTool(static_cast<Tool>(index));
    }
    void togglePin(CCObject* sender) {
        auto i=static_cast<std::size_t>(static_cast<CCNode*>(sender)->getTag());
        if (i>=quick.size()) return;
        auto mod=Mod::get();
        mod->setSettingValue<bool>(quick[i],!mod->getSettingValue<bool>(quick[i]));
        refresh();
    }
    bool init() override {
        if (!surface(500,295,"Editor Tools","ESTUDIO CREATIVO   /   ATAJOS CONFIGURABLES",skin::lavender)) return false;
        constexpr std::array desc {"Toma muestras, guarda colores y aplica RGB o HSV.",
            "Reduce estructuras respetando la forma y las hitboxes.",
            "Captura poses y exporta animaciones nativas.",
            "Simula gravedad y rebotes y genera el recorrido.",
            "Importa arte privado, hitboxes y objetos musicales."};
        for (std::size_t i=0;i<names.size();++i) {
            auto y=214.f-37.f*float(i);
            skin::round(m_background,12,y-16,476,32,7,skin::panel,skin::border,.4f);
            auto button=chip(icons[i],39,y,38,23,menu_selector(Hub::choose));
            button.item->setTag(int(i));
            primary(button,hues[i]);
            label(names[i],67,y+5,10.7f,skin::bright,true);
            label(desc[i],67,y-7,8.1f,skin::dim,true);
            chip("Abrir",366,y,61,22,menu_selector(Hub::choose)).item->setTag(int(i));
            pinned[i]=chip("",446,y,63,22,menu_selector(Hub::togglePin));
            pinned[i].item->setTag(int(i));
        }
        label("F7: herramientas    /    F6: capturar pose    /    Rueda: zoom con camara libre",24,25,8.5f,skin::dim,true);
        refresh();
        return true;
    }
public:
    static void openTool(Tool which) { tools_ui::open(which); }
    static bool toggle() {
        if (ChildPopup::closeIfOpen()) return true;
        if (PickerPanel::isOpen()) return PickerPanel::toggle();
        if (!picker::preview::editorLayer()) return PickerPanel::toggle();
        auto node=new Hub;
        if (!node->init()) {delete node;return false;}
        node->autorelease();node->setID("akiomae.color-picker/hub");node->activate();
        return true;
    }
};
void open(Tool tool) {
    switch (tool) {
        case Tool::Picker: PickerPanel::toggle();break;
        case Tool::Optimize: OptimizePanel::open({},{});break;
        case Tool::Animation: AnimationPanel::open();break;
        case Tool::Physics: PhysicsPanel::open();break;
        case Tool::Objects: PropsPanel::open();break;
    }
}
}
