class EditorToolsDock final : public CCNode {
    using Tool=tools_ui::Tool;
    using Transport=picker::studio::Transport;
    using Recorder=picker::studio::Recorder;
    struct Button { CCMenuItemSpriteExtra* item=nullptr; CCDrawNode* art=nullptr; };
    enum Icon { Logo=5, Lock, Unlock, Pause, Play, Capture };
    EditorUI* m_ui=nullptr;
    CCMenu* m_menu=nullptr;
    Button m_home,m_camera,m_song,m_capture;
    std::array<Button,5> m_tools{};
    std::array<CCPoint,5> m_slots{};
    std::array<bool,5> m_pin{};
    std::vector<CCRect> m_occupied;
    CCPoint m_homePoint{};
    CCSize m_screen{};
    float m_refresh=1.f,m_open=0.f;
    bool m_canExpand=false,m_lastCamera=false,m_lastSong=false;
    static constexpr float size=24.f, gap=4.f;

    void draw(Button const& b,int icon,unsigned tint,bool active) {
        auto d=b.art;
        d->clear();
        skin::round(d,0,0,size,size,6,active?0x4B3369:skin::panel,active?tint:skin::border,.65f);
        auto ink=skin::ink(tint);
        auto line=[&](float x,float y,float u,float v,float weight=.76f) {d->drawSegment({x,y},{u,v},weight,ink);};
        auto square=[&](float x,float y,float w,float h) {line(x,y,x+w,y);line(x+w,y,x+w,y+h);line(x+w,y+h,x,y+h);line(x,y+h,x,y);};
        switch (icon) {
            case Logo: for (float x:{7.5f,14.f}) for (float y:{7.5f,14.f}) square(x,y,3,3);break;
            case 0: skin::eyedropper(d,12,11.6f,.79f,tint);break;
            case 1: square(6.5f,6.5f,11,11);line(9,15,15,9);line(12,9,15,9);line(15,9,15,12);break;
            case 2: line(6.5f,8,17.5f,16);d->drawDot({6.5f,8},2.f,ink);d->drawDot({17.5f,16},2.f,ink);break;
            case 3: line(6.5f,6.5f,17.5f,6.5f);line(7,7.5f,13,15);d->drawDot({14.5f,15.5f},2.4f,ink);break;
            case 4: square(6,7,12,10);line(7.5f,9,11,13);line(11,13,16,8);break;
            case Lock: case Unlock:
                square(7.5f,6.5f,9,7);line(9.5f,13.5f,9.5f,17);line(9.5f,17,14.5f,17);
                if (icon==Lock) line(14.5f,17,14.5f,13.5f);
                else line(14.5f,17,14.5f,15.7f);
                d->drawDot({12,10},.9f,ink);break;
            case Pause: line(9,8,9,16,1.3f);line(15,8,15,16,1.3f);break;
            case Play: {CCPoint shape[]={{9,7},{17,12},{9,17}};d->drawPolygon(shape,3,ink,0,ink);break;}
            case Capture: d->drawDot({12,12},4,ink);line(5,12,7,12);line(17,12,19,12);break;
        }
    }
    Button control(char const* id,int icon,unsigned tint,SEL_MenuHandler click,int index=0) {
        auto body=CCNode::create();body->setContentSize({size,size});
        auto art=CCDrawNode::create();body->addChild(art);
        auto item=CCMenuItemSpriteExtra::create(body,this,click);
        item->setID(id);item->setTag(index);item->setVisible(false);item->setEnabled(false);
        m_menu->addChild(item);
        draw({item,art},icon,tint,false);
        return {item,art};
    }
    static bool shown(CCNode* node) {
        if (!node) return false;
        for (;node;node=node->getParent()) if (!node->isVisible()) return false;
        return true;
    }
    CCPoint center(CCNode* node) {
        auto s=node->getContentSize();
        return convertToNodeSpace(node->convertToWorldSpace({s.width/2.f,s.height/2.f}));
    }
    void occupied(CCNode* node,int level) {
        if (node==this || !node->isVisible() || !level) return;
        if (auto item=typeinfo_cast<CCMenuItem*>(node)) {
            auto s=item->getContentSize();
            auto a=convertToNodeSpace(item->convertToWorldSpace({0,0}));
            auto b=convertToNodeSpace(item->convertToWorldSpace({s.width,s.height}));
            auto w=std::abs(a.x-b.x),h=std::abs(a.y-b.y);
            if (w>2 && h>2 && w<m_screen.width*.8f && h<m_screen.height*.6f)
                m_occupied.emplace_back(std::min(a.x,b.x)-1,std::min(a.y,b.y)-1,w+2,h+2);
            return;
        }
        auto children=node->getChildren();
        for (unsigned i=0;children && i<children->count();++i) occupied(static_cast<CCNode*>(children->objectAtIndex(i)),level-1);
    }
    static CCRect hit(CCPoint p,float pad=0.f) {
        return {p.x-size/2-pad,p.y-size/2-pad,size+pad*2,size+pad*2};
    }
    bool free(CCPoint p) const {
        if (p.x<15 || p.x>m_screen.width-15 || p.y<15 || p.y>m_screen.height-15) return false;
        const auto r=hit(p);
        return std::ranges::none_of(m_occupied,[&](auto const& o) {
            return r.getMinX()<o.getMaxX() && r.getMaxX()>o.getMinX() && r.getMinY()<o.getMaxY() && r.getMaxY()>o.getMinY();
        });
    }
    std::optional<CCPoint> findSlot(CCPoint expect,int tray,float rangeX,float rangeY) const {
        std::optional<CCPoint> out;
        float score=1.e9f;
        for (float y=expect.y-rangeY;y<=expect.y+rangeY;y+=5.f) {
            for (float x=expect.x-rangeX;x<=expect.x+rangeX;x+=5.f) {
                CCPoint p{x,y};
                if (!free(p)) continue;
                bool fits=true;
                for (int i=1;i<=tray;++i) if (!free({x-float(i)*(size+gap),y})) {fits=false;break;}
                if (!fits) continue;
                float d=(x-expect.x)*(x-expect.x)+(y-expect.y)*(y-expect.y)*1.2f;
                if (d<score) {score=d;out=p;}
            }
        }
        return out;
    }
    void set(Button const& b,std::optional<CCPoint> p) {
        b.item->setVisible(p.has_value());b.item->setEnabled(p.has_value());
        if (p) { b.item->setPosition(*p);m_occupied.push_back(hit(*p,2)); }
    }
    void reflow() {
        m_screen=CCDirector::sharedDirector()->getWinSize();
        m_occupied.clear();
        occupied(m_ui,5);
        auto transport=Transport::from(m_ui->m_editorLayer);
        bool test=transport && transport->testing();
        auto record=Recorder::from(m_ui->m_editorLayer);
        std::optional<CCPoint> camera,song,capture,home;
        if (test) {
            auto btn=shown(m_ui->m_playtestStopBtn)?m_ui->m_playtestStopBtn:m_ui->m_playtestBtn;
            if (btn) {auto p=center(btn);camera=findSlot({p.x+29,p.y},0,55,35);}
        } else if (m_ui->m_isPlayingMusic && m_ui->m_playbackBtn) {
            auto p=center(m_ui->m_playbackBtn);song=findSlot({p.x+28,p.y},0,55,35);
        }
        set(m_camera,camera);set(m_song,song);
        int pinned=0;
        for (std::size_t i=0;i<m_pin.size();++i) {
            m_pin[i]=Mod::get()->getSettingValue<bool>(tools_ui::quick[i]);
            if (m_pin[i]) ++pinned;
        }
        m_canExpand=false;
        bool showDock=Mod::get()->getSettingValue<bool>("editor-button") && !test;
        if (showDock) {
            auto anchor=CCPoint{m_screen.width-29,m_screen.height-75};
            if (shown(m_ui->m_editObjectBtn)) {
                auto p=center(m_ui->m_editObjectBtn);anchor=CCPoint{p.x-38,p.y-31};
                if (shown(m_ui->m_deselectBtn)) {
                    auto b=center(m_ui->m_deselectBtn);anchor=CCPoint{std::min(p.x,b.x)-39,b.y};
                    if (shown(m_ui->m_goToLayerBtn)) anchor.x=std::min(anchor.x,center(m_ui->m_goToLayerBtn).x-32);
                }
            }
            if (pinned) {
                home=findSlot(anchor,pinned,58,51);
                m_canExpand=home.has_value();
            }
            if (!home) home=findSlot(anchor,0,85,55);
        }
        set(m_home,home);
        if (home) {
            m_homePoint=*home;
            int n=0;
            if (m_canExpand) for (std::size_t i=0;i<m_slots.size();++i) if (m_pin[i]) {
                auto p=CCPoint{home->x-float(++n)*(size+gap),home->y};
                m_slots[i]=p;m_occupied.push_back(hit(p,1));
            }
        }
        if (record && record->active() && !record->physical && showDock && home) capture=findSlot({home->x,home->y+31},0,21,22);
        set(m_capture,capture);
    }
    void step(float dt) {
        auto transport=Transport::from(m_ui->m_editorLayer);
        if (transport && transport->locked()) transport->pointer(dt);
        if ((m_refresh-=dt)<=0 || (transport && transport->locked()!=m_lastCamera) ||
            (transport && transport->musicPaused()!=m_lastSong)) {
            m_refresh=.27f;
            reflow();
            m_lastCamera=transport && transport->locked();m_lastSong=transport && transport->musicPaused();
            draw(m_camera,m_lastCamera?Unlock:Lock,skin::mint,m_lastCamera);
            draw(m_song,m_lastSong?Play:Pause,skin::lavender,m_lastSong);
        }
        auto p=convertToNodeSpace(geode::cocos::getMousePos());
        bool hovering=m_canExpand && m_home.item->isVisible() && hit(m_homePoint,4).containsPoint(p);
        if (!hovering && m_canExpand && m_open>.08f) {
            for (std::size_t i=0;i<m_pin.size();++i) if (m_pin[i] && hit(m_slots[i],4.f).containsPoint(p)) {hovering=true;break;}
        }
        m_open=std::clamp(m_open+(hovering?1.f:-1.f)*std::clamp(dt,0.f,.08f)*6.f,0.f,1.f);
        const auto t=1.f-(1.f-m_open)*(1.f-m_open)*(1.f-m_open);
        for (std::size_t i=0;i<m_tools.size();++i) {
            auto item=m_tools[i].item;
            bool show=m_pin[i] && m_canExpand && m_open>.01f;
            item->setVisible(show);item->setEnabled(show && t>.92f);
            if (show) {
                item->setScale(.55f+.45f*t);
                item->setPosition({m_homePoint.x+(m_slots[i].x-m_homePoint.x)*t,m_homePoint.y});
            }
        }
    }
    void openHub(CCObject*) {tools_ui::Hub::toggle();}
    void openQuick(CCObject* sender) {tools_ui::open(static_cast<Tool>(static_cast<CCNode*>(sender)->getTag()));}
    void toggleCamera(CCObject*) {
        if (auto t=Transport::from(m_ui->m_editorLayer);t && t->testing()) {
            auto locked=t->toggleCamera();
            Notification::create(locked?"Camara libre: arrastra con rueda o usa Ctrl + flechas.":"La camara sigue al jugador.",NotificationIcon::Info)->show();
        }
    }
    void toggleSong(CCObject*) {
        if (auto t=Transport::from(m_ui->m_editorLayer);t && !t->toggleMusic())
            Notification::create("Inicia la vista previa de la cancion primero.",NotificationIcon::Warning)->show();
    }
    void record(CCObject*) {captureHere(m_ui->m_editorLayer);}
public:
    static bool captureHere(LevelEditorLayer* layer) {
        if (auto record=Recorder::from(layer)) {
            auto ok=record->capture();
            auto message=ok && record->frames.size()==1?"Pose inicial guardada. Mueve el objeto y vuelve a capturar.":record->status;
            Notification::create(message,ok?NotificationIcon::Success:NotificationIcon::Warning)->show();
            return true;
        }
        return false;
    }
    static void install(EditorUI* ui) {
        auto dock=new EditorToolsDock;
        if (!dock->init()) {delete dock;return;}
        dock->m_ui=ui;
        dock->setID("akiomae.color-picker/tools-dock");
        dock->m_menu=CCMenu::create();
        dock->m_menu->setPosition({0,0});
        dock->addChild(dock->m_menu);
        dock->m_home=dock->control("akiomae.color-picker/open",Logo,skin::lavender,menu_selector(EditorToolsDock::openHub));
        dock->m_camera=dock->control("camera-lock",Lock,skin::mint,menu_selector(EditorToolsDock::toggleCamera));
        dock->m_song=dock->control("music-pause",Pause,skin::lavender,menu_selector(EditorToolsDock::toggleSong));
        dock->m_capture=dock->control("capture-pose",Capture,0xf8bd90,menu_selector(EditorToolsDock::record));
        for (std::size_t i=0;i<dock->m_tools.size();++i)
            dock->m_tools[i]=dock->control(tools_ui::quick[i],int(i),tools_ui::hues[i],menu_selector(EditorToolsDock::openQuick),int(i));
        dock->m_home.item->setZOrder(3);
        ui->addChild(dock,15);
        dock->step(0.f);
        dock->schedule(schedule_selector(EditorToolsDock::step),1.f/40.f);
        dock->release();
    }
};
