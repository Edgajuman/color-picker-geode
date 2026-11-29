#include <Geode/Geode.hpp>
#include <Geode/modify/CCEGLView.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/utils/general.hpp>
#include "EditorColor.hpp"
#include "WindowsPick.hpp"
#include <cstdio>
#include <numbers>
#include <string>

using namespace geode::prelude;

namespace {
using picker::RGB;
using picker::editor::Mode;
using picker::editor::Part;
using picker::win::State;
using picker::win::Result;

picker::win::GamePick& gamePick() { static auto* value=new picker::win::GamePick; return *value; }
picker::win::DesktopPick& desktopPick() { static auto* value=new picker::win::DesktopPick; return *value; }
picker::editor::ColorEdit& colorEdit() { static picker::editor::ColorEdit value; return value; }

template<class T>
T glExtension(char const* name) {
    auto proc=wglGetProcAddress(name);
    const auto value=reinterpret_cast<std::intptr_t>(proc);
    return value==-1 || value<4 ? nullptr : reinterpret_cast<T>(proc);
}
std::optional<RGB> readGamePixel(int x,int y) {
    struct Extensions {
        HGLRC context=nullptr;
        using Bind=void(APIENTRY*)(GLenum,GLuint);
        Bind framebuffer=nullptr,buffer=nullptr;
    };
    static Extensions ext;
    auto context=wglGetCurrentContext();
    if (!context) return {};
    if (ext.context!=context) {
        ext={context,glExtension<Extensions::Bind>("glBindFramebuffer"),glExtension<Extensions::Bind>("glBindBuffer")};
    }
    constexpr GLenum readFramebuffer=0x8CA8, readFramebufferBinding=0x8CAA;
    constexpr GLenum pixelPackBuffer=0x88EB, pixelPackBufferBinding=0x88ED;
    GLint fbo=0,pbo=0;
    if (ext.framebuffer) {
        glGetIntegerv(readFramebufferBinding,&fbo);
        if (fbo) ext.framebuffer(readFramebuffer,0);
    }
    if (ext.buffer) {
        glGetIntegerv(pixelPackBufferBinding,&pbo);
        if (pbo) ext.buffer(pixelPackBuffer,0);
    }
    GLint previousRead=0, doubleBuffered=0;
    glGetIntegerv(GL_READ_BUFFER,&previousRead);
    glGetIntegerv(GL_DOUBLEBUFFER,&doubleBuffered);
    glReadBuffer(doubleBuffered ? GL_BACK : GL_FRONT);
    constexpr std::array<GLenum,4> packs {GL_PACK_ALIGNMENT,GL_PACK_ROW_LENGTH,GL_PACK_SKIP_ROWS,GL_PACK_SKIP_PIXELS};
    GLint saved[packs.size()] {};
    for (unsigned i=0;i<packs.size();++i) {
        glGetIntegerv(packs[i],&saved[i]);
        glPixelStorei(packs[i],i==0 ? 1 : 0);
    }
    constexpr std::array<GLubyte,3> sentinel {0x2e,0x4f,0xae};
    auto bytes=sentinel;
    glReadPixels(x,y,1,1,GL_RGB,GL_UNSIGNED_BYTE,bytes.data());
    bool read=true;
    if (bytes==sentinel) {
        bytes={0x83,0x5a,0x21};
        glReadPixels(x,y,1,1,GL_RGB,GL_UNSIGNED_BYTE,bytes.data());
        read=bytes==sentinel;
    }
    for (unsigned i=0;i<packs.size();++i) glPixelStorei(packs[i],saved[i]);
    glReadBuffer(static_cast<GLenum>(previousRead));
    if (fbo) ext.framebuffer(readFramebuffer,static_cast<GLuint>(fbo));
    if (pbo) ext.buffer(pixelPackBuffer,static_cast<GLuint>(pbo));
    if (read) return RGB{bytes[0],bytes[1],bytes[2]};
    return {};
}

namespace skin {
constexpr unsigned surface=0x151221, border=0x37304B, panel=0x201A30, button=0x302640;
constexpr unsigned bright=0xF9F5FF, dim=0xC5B8DB, lavender=0xBF9AFF, mint=0x95EBDD, warn=0xF8B1AA;

ccColor4F ink(unsigned color,float alpha=1.f) {
    auto c=RGB::fromPacked(color);
    return {c.r/255.f,c.g/255.f,c.b/255.f,alpha};
}
void round(CCDrawNode* draw,float x,float y,float w,float h,float radius,unsigned fill,unsigned line,float lineWidth=.6f) {
    std::array<CCPoint,20> vertices;
    const std::array<CCPoint,4> centers {{{x+w-radius,y+radius},{x+w-radius,y+h-radius},
        {x+radius,y+h-radius},{x+radius,y+radius}}};
    const auto quarter=std::numbers::pi_v<float>/2;
    for (unsigned corner=0;corner<4;++corner) for (unsigned step=0;step<5;++step) {
        auto angle=quarter*(float(corner)-1+step/4.f);
        vertices[corner*5+step]=CCPoint{centers[corner].x+radius*std::cos(angle),centers[corner].y+radius*std::sin(angle)};
    }
    draw->drawPolygon(vertices.data(),static_cast<unsigned>(vertices.size()),ink(fill),lineWidth,ink(line));
}
void eyedropper(CCDrawNode* draw,float x,float y,float scale,unsigned color) {
    auto point=[&](float dx,float dy) { return CCPoint{x+dx*scale,y+dy*scale}; };
    draw->drawSegment(point(-4.5f,-4.5f),point(2.3f,2.3f),1.08f*scale,ink(bright));
    draw->drawSegment(point(1.25f,1.25f),point(5.2f,5.2f),2.15f*scale,ink(color));
    draw->drawSegment(point(-.9f,2.65f),point(2.65f,-.9f),.83f*scale,ink(color));
    draw->drawDot(point(-5.4f,-5.65f),.85f*scale,ink(color));
}
CCLabelTTF* label(CCNode* parent,char const* words,float x,float y,float size,unsigned color,bool left=false) {
    auto result=CCLabelTTF::create(words,"Arial",size);
    result->setColor(picker::editor::native(RGB::fromPacked(color)));
    result->setAnchorPoint({left?0.f:.5f,.5f});
    result->setPosition({x,y});
    parent->addChild(result);
    return result;
}
}

class PickerPanel final : public Popup {
    static constexpr float Width=410,Height=258;
    enum class Capture { None, Game, Desktop };
    struct Chip {
        CCMenuItemSpriteExtra* item=nullptr;
        CCDrawNode* draw=nullptr;
        CCLabelTTF* text=nullptr;
        float w=0,h=0;
    };
    static inline PickerPanel* s_open=nullptr;
    Capture m_capture=Capture::None;
    Mode m_mode=Mode::Channel;
    Part m_part=Part::Base;
    std::optional<RGB> m_sample;
    CCDrawNode* m_swatch=nullptr;
    CCLabelTTF *m_hex=nullptr,*m_rgb=nullptr,*m_description=nullptr,*m_summary=nullptr,*m_status=nullptr;
    Chip m_channel,m_hsv,m_base,m_detail,m_apply,m_undo,m_copy;

    static LevelEditorLayer* currentEditor() {
        auto editor=LevelEditorLayer::get();
        auto ui=EditorUI::get();
        return editor && ui && editor->m_editorUI==ui && editor->m_playbackMode!=PlaybackMode::Playing ? editor : nullptr;
    }
    std::string hex() const {
        if (!m_sample) return "#------";
        char value[8];
        std::snprintf(value,sizeof(value),"#%06X",m_sample->packed());
        return value;
    }
    static void paint(Chip const& chip,unsigned background,unsigned foreground,bool outline=false) {
        chip.draw->clear();
        skin::round(chip.draw,0,0,chip.w,chip.h,6,background,outline?skin::lavender:skin::border,outline?.8f:.45f);
        chip.text->setColor(picker::editor::native(RGB::fromPacked(foreground)));
    }
    Chip chip(char const* title,float x,float y,float w,float h,SEL_MenuHandler callback,unsigned accent=0) {
        auto content=CCNode::create();
        content->setContentSize({w,h});
        auto draw=CCDrawNode::create();
        content->addChild(draw);
        auto text=skin::label(content,title,w/2+(accent?7.f:0.f),h/2,10.1f,skin::bright);
        auto item=CCMenuItemSpriteExtra::create(content,this,callback);
        item->setPosition({x,y});
        m_buttonMenu->addChild(item);
        Chip result {item,draw,text,w,h};
        paint(result,skin::button,skin::bright);
        if (accent) skin::eyedropper(draw,16,h/2,1.f,accent);
        return result;
    }
    void status(std::string const& text,unsigned color=skin::dim) {
        m_status->setString(text.c_str());
        m_status->setColor(picker::editor::native(RGB::fromPacked(color)));
    }
    void refresh() {
        paint(m_channel,m_mode==Mode::Channel?0x493268:skin::panel,skin::bright,m_mode==Mode::Channel);
        paint(m_hsv,m_mode==Mode::HSV?0x493268:skin::panel,skin::bright,m_mode==Mode::HSV);
        paint(m_base,m_part==Part::Base?0x493268:skin::panel,skin::bright,m_part==Part::Base);
        paint(m_detail,m_part==Part::Detail?0x493268:skin::panel,skin::bright,m_part==Part::Detail);
        auto editor=currentEditor();
        auto ui=editor?editor->m_editorUI:nullptr;
        auto selected=ui?ui->getSelectedObjects():nullptr;
        auto count=selected?selected->count():0;
        m_summary->setString(ui ? fmt::format("{} en seleccion",count).c_str() : "Sin editor abierto");
        m_description->setString(m_mode==Mode::Channel ? "Crea un canal libre; no cambia otros objetos."
            : "Conserva el canal y ajusta el HSV de cada objeto.");
        m_hex->setString(hex().c_str());
        m_rgb->setString(m_sample?fmt::format("RGB  {} / {} / {}",m_sample->r,m_sample->g,m_sample->b).c_str()
            :"Elige un color para empezar.");
        m_swatch->clear();
        skin::round(m_swatch,24,149,57,48,9,m_sample?m_sample->packed():skin::button,skin::dim,.6f);
        if (!m_sample) skin::eyedropper(m_swatch,52,173,1.62f,skin::lavender);
        bool canApply=m_sample && count;
        bool canUndo=colorEdit().canUndo(editor);
        m_apply.item->setEnabled(canApply);
        m_undo.item->setEnabled(canUndo);
        m_copy.item->setEnabled(m_sample.has_value());
        paint(m_apply,canApply?skin::lavender:skin::button,canApply?skin::surface:skin::dim);
        paint(m_undo,skin::panel,canUndo?skin::bright:skin::dim);
        paint(m_copy,skin::button,m_sample?skin::bright:skin::dim);
    }
    void finish(Result result) {
        if (m_capture==Capture::Game) gamePick().reset();
        m_capture=Capture::None;
        unschedule(schedule_selector(PickerPanel::poll));
        setVisible(true);
        if (result.state==State::Selected) {
            m_sample=result.color;
            Mod::get()->setSavedValue<int64_t>("last-rgb",static_cast<int64_t>(m_sample->packed()));
            status(currentEditor()?"Color listo. Elige como aplicarlo.":"Color guardado. Puedes aplicarlo al abrir el editor.",skin::mint);
        } else if (result.state==State::Cancelled) status("Seleccion cancelada.");
        else status("No se pudo leer ese pixel. Prueba con una zona visible.",skin::warn);
        refresh();
    }
    void start(Capture capture) {
        if (m_capture!=Capture::None) return;
        auto window=picker::win::gameWindow();
        if (!window) { status("No se encontro la ventana de Geometry Dash.",skin::warn); return; }
        m_capture=capture;
        setVisible(false);
        bool started=capture==Capture::Game ? gamePick().begin(window) : desktopPick().begin(window);
        if (!started) { finish({State::Unavailable,{}}); return; }
        schedule(schedule_selector(PickerPanel::poll),.05f);
    }
    void poll(float) {
        if (m_capture==Capture::None) return;
        auto result=m_capture==Capture::Game?gamePick().poll():desktopPick().poll();
        if (result.state!=State::Selecting) finish(result);
    }
    void onGame(CCObject*) { start(Capture::Game); }
    void onDesktop(CCObject*) { start(Capture::Desktop); }
    void onChannel(CCObject*) { m_mode=Mode::Channel; refresh(); }
    void onHSV(CCObject*) { m_mode=Mode::HSV; refresh(); }
    void onBase(CCObject*) { m_part=Part::Base; refresh(); }
    void onDetail(CCObject*) { m_part=Part::Detail; refresh(); }
    void onCopy(CCObject*) {
        if (m_sample) {
            bool copied=geode::utils::clipboard::write(hex());
            status(copied?"HEX copiado.":"No se pudo copiar el HEX.",copied?skin::mint:skin::warn);
        }
    }
    void onApply(CCObject*) {
        if (!m_sample) return;
        auto layer=currentEditor();
        auto result=colorEdit().apply(layer?layer->m_editorUI:nullptr,layer,m_part,m_mode,*m_sample);
        if (result.failure) { status(result.failure,skin::warn); return; }
        auto reply=result.channel ? fmt::format("Canal {}: {} aplicados",result.channel,result.changed)
            : fmt::format("HSV: {} ajustados",result.changed);
        if (result.approximate) reply+=fmt::format(" / {} aproximados",result.approximate);
        if (result.skipped) reply+=fmt::format(" / {} omitidos",result.skipped);
        status(reply,skin::mint);
        refresh();
    }
    void onUndo(CCObject*) {
        if (auto layer=currentEditor()) {
            auto count=colorEdit().undo(layer->m_editorUI,layer);
            status(count?fmt::format("Ultimo ajuste revertido en {} objetos.",count):"No quedan objetos para revertir.",skin::mint);
            refresh();
        }
    }
    void onCloseTap(CCObject* sender) { onClose(sender); }
    bool init() {
        if (!Popup::init(Width,Height)) return false;
        auto view=CCDirector::sharedDirector()->getWinSize();
        m_mainLayer->setScale(std::min({1.13f,(view.width-16)/Width,(view.height-16)/Height}));
        m_bgSprite->setVisible(false);
        m_closeBtn->setVisible(false);
        m_buttonMenu->setAnchorPoint({0,0});
        m_buttonMenu->setPosition({0,0});
        auto background=CCDrawNode::create();
        m_mainLayer->addChild(background,-3);
        skin::round(background,0,0,Width,Height,14,skin::surface,skin::border);
        skin::round(background,12,209,386,37,9,skin::panel,skin::border,.45f);
        skin::round(background,12,138,386,66,9,skin::panel,skin::border,.45f);
        skin::round(background,12,13,386,31,7,skin::panel,skin::border,.45f);
        skin::round(background,21,217,22,22,6,0x4A3365,skin::border,.3f);
        skin::eyedropper(background,32,228,1.f,skin::lavender);
        skin::label(m_mainLayer,"Color Picker",52,231,15.f,skin::bright,true);
        skin::label(m_mainLayer,"GOTEROS  /  EDITOR DE GEOMETRY DASH",53,218,7.2f,skin::dim,true);
        m_summary=skin::label(m_mainLayer,"",350,229,8.f,skin::dim);
        m_swatch=CCDrawNode::create();
        m_mainLayer->addChild(m_swatch,-1);
        m_hex=skin::label(m_mainLayer,"",94,182,20.f,skin::bright,true);
        m_rgb=skin::label(m_mainLayer,"",95,160,8.9f,skin::dim,true);
        m_copy=chip("Copiar HEX",342,171,91,23,menu_selector(PickerPanel::onCopy));
        chip("Gotero del juego",108,116,170,27,menu_selector(PickerPanel::onGame),skin::lavender);
        chip("Gotero de Windows",302,116,170,27,menu_selector(PickerPanel::onDesktop),skin::mint);
        skin::label(m_mainLayer,"APLICAR COMO",23,92,7.3f,skin::dim,true);
        skin::label(m_mainLayer,"PARTE DEL OBJETO",224,92,7.3f,skin::dim,true);
        m_channel=chip("Canal RGB",65,74,86,22,menu_selector(PickerPanel::onChannel));
        m_hsv=chip("HSV",155,74,81,22,menu_selector(PickerPanel::onHSV));
        m_base=chip("Base",262,74,80,22,menu_selector(PickerPanel::onBase));
        m_detail=chip("Detalle",347,74,80,22,menu_selector(PickerPanel::onDetail));
        m_description=skin::label(m_mainLayer,"",24,53,8.9f,skin::dim,true);
        m_status=skin::label(m_mainLayer,"",22,28,8.3f,skin::dim,true);
        m_undo=chip("Revertir",285,28,58,20,menu_selector(PickerPanel::onUndo));
        m_apply=chip("Aplicar",354,28,69,20,menu_selector(PickerPanel::onApply));
        chip("x",383,229,21,21,menu_selector(PickerPanel::onCloseTap));
        m_summary->setAnchorPoint({1,.5f});
        m_summary->setPosition({366,229});
        auto stored=Mod::get()->getSavedValue<int64_t>("last-rgb",-1);
        if (stored>=0 && stored<=0xFFFFFF) m_sample=RGB::fromPacked(static_cast<unsigned>(stored));
        status("Clic para tomar el color. Esc cancela el gotero.");
        refresh();
        return true;
    }
    void releaseCapture() {
        if (m_capture==Capture::Game) gamePick().reset();
        if (m_capture==Capture::Desktop) desktopPick().stop();
        m_capture=Capture::None;
        if (s_open==this) s_open=nullptr;
    }
    void onClose(CCObject* sender) override {
        releaseCapture();
        Popup::onClose(sender);
    }
    void onExit() override {
        releaseCapture();
        Popup::onExit();
    }
public:
    static bool toggle() {
        if (s_open) {
            if (s_open->m_capture==Capture::Game) s_open->finish({State::Cancelled,{}});
            else if (s_open->m_capture==Capture::None) s_open->onClose(nullptr);
            return true;
        }
        auto scene=CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return false;
        auto picker=new PickerPanel;
        if (!picker->init()) { delete picker; return false; }
        picker->autorelease();
        picker->setID("akiomae.color-picker/panel");
        s_open=picker;
        picker->show();
        return true;
    }
};
}

class $modify(PickerRenderHook,CCEGLView) {
    void swapBuffers() {
        if (gamePick().pending()) {
            if (auto dc=wglGetCurrentDC()) gamePick().frame(picker::win::topWindow(WindowFromDC(dc)),readGamePixel);
        }
        CCEGLView::swapBuffers();
    }
};

class $modify(PickerEditorHook,EditorUI) {
    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;
        colorEdit().clear();
        if (!Mod::get()->getSettingValue<bool>("editor-button")) return true;
        auto menu=CCMenu::create();
        menu->setID("akiomae.color-picker/editor-menu");
        auto screen=CCDirector::sharedDirector()->getWinSize();
        menu->setPosition({screen.width-38.f,screen.height-47.f});
        auto graphic=CCNode::create();
        graphic->setContentSize({26,23});
        auto draw=CCDrawNode::create();
        graphic->addChild(draw);
        skin::round(draw,0,0,26,23,6,skin::panel,skin::lavender,.6f);
        skin::eyedropper(draw,13,11.5f,1.12f,skin::lavender);
        auto item=CCMenuItemSpriteExtra::create(graphic,this,menu_selector(PickerEditorHook::onOpenPicker));
        item->setID("akiomae.color-picker/open");
        menu->addChild(item);
        addChild(menu,14);
        return true;
    }
    void onOpenPicker(CCObject*) { PickerPanel::toggle(); }
};

$on_mod(Loaded) {
    listenForKeybindSettingPresses("open-picker",[](Keybind const&,bool down,bool repeat,double) {
        if (!down || repeat) return false;
        return PickerPanel::toggle();
    });
}

$on_game(Exiting) {
    gamePick().reset();
    desktopPick().stop();
    colorEdit().clear();
}
