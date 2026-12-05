#include <Geode/Geode.hpp>
#include <Geode/modify/CCEGLView.hpp>
#include <Geode/modify/CCMouseDispatcher.hpp>
#include <Geode/modify/DrawGridLayer.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/binding/Slider.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include "EditorOptimize.hpp"
#include "EditorRecorder.hpp"
#include "EditorTransport.hpp"
#include "LocalProps.hpp"
#include "Palette.hpp"
#include "WindowsPick.hpp"
#include <cstdio>
#include <functional>
#include <numbers>
#include <string>

using namespace geode::prelude;

namespace {
using picker::RGB;
using picker::editor::Mode;
using picker::editor::Part;
using picker::win::State;
using picker::win::Result;

picker::win::GamePick* gamePicker=nullptr;
picker::win::DesktopPick* desktopPicker=nullptr;
picker::win::GamePick& gamePick() { if (!gamePicker) gamePicker=new picker::win::GamePick; return *gamePicker; }
picker::win::DesktopPick& desktopPick() { if (!desktopPicker) desktopPicker=new picker::win::DesktopPick; return *desktopPicker; }
picker::editor::ColorEdit& colorEdit() { static picker::editor::ColorEdit value; return value; }
picker::palette::Catalog& colors() {
    static auto catalog=picker::palette::Catalog::load(Mod::get()->getSavedValue<std::string>("color-catalog-v1",""));
    return catalog;
}
void saveCatalog() { Mod::get()->setSavedValue<std::string>("color-catalog-v1",colors().save()); }
std::string hexColor(RGB color) {
    char value[8];
    std::snprintf(value,sizeof(value),"#%06X",color.packed());
    return value;
}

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

class StudioPopup : public Popup {
protected:
    struct Chip {
        CCMenuItemSpriteExtra* item=nullptr;
        CCDrawNode* draw=nullptr;
        CCLabelTTF* text=nullptr;
        float w=0,h=0;
    };
    CCDrawNode* m_background=nullptr;
    bool prepare(float width,float height) {
        if (!Popup::init(width,height)) return false;
        auto view=CCDirector::sharedDirector()->getWinSize();
        m_mainLayer->setScale(std::min({1.14f,(view.width-14)/width,(view.height-14)/height}));
        m_bgSprite->setVisible(false);
        m_closeBtn->setVisible(false);
        m_buttonMenu->setAnchorPoint({0,0});
        m_buttonMenu->setPosition({0,0});
        m_background=CCDrawNode::create();
        m_mainLayer->addChild(m_background,-3);
        skin::round(m_background,0,0,width,height,14,skin::surface,skin::border);
        return true;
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
    CCLabelTTF* label(char const* title,float x,float y,float size,unsigned color=skin::dim,bool left=false) {
        return skin::label(m_mainLayer,title,x,y,size,color,left);
    }
    static void bounded(CCLabelTTF* label,std::string const& text,float width) {
        label->setScale(1.f);
        label->setString(text.c_str());
        float used=label->getContentSize().width;
        if (used>width) label->setScale(width/used);
    }
    void closeTap(CCObject* sender) { onClose(sender); }
};

class ChildPopup : public StudioPopup {
    static inline ChildPopup* s_active=nullptr;
protected:
    std::function<void()> m_return;
    void activate() { s_active=this; show(); }
    void onExit() override {
        auto active=s_active==this;
        if (s_active==this) s_active=nullptr;
        Popup::onExit();
        if (active && m_return) m_return();
    }
public:
    static bool isOpen() { return s_active!=nullptr; }
    static bool closeIfOpen() {
        if (!s_active) return false;
        s_active->onClose(nullptr);
        return true;
    }
};

class LibraryPanel final : public ChildPopup {
    static constexpr unsigned Page=15;
    static constexpr float Width=432,Height=262;
    using Filter=picker::palette::View;
    using Flag=picker::palette::Flag;
    struct Cell { Chip chip; CCLabelTTF* flags=nullptr; };
    std::array<Cell,Page> m_cells;
    std::vector<picker::palette::Entry> m_list;
    Filter m_filter=Filter::Recent;
    unsigned m_page=0;
    Chip m_recent,m_pinned,m_favorites,m_previous,m_next;
    CCLabelTTF *m_count=nullptr,*m_empty=nullptr,*m_pageLabel=nullptr;
    std::function<void(RGB)> m_picked;

    void render() {
        m_list=colors().entries(m_filter);
        unsigned pages=std::max(1u,static_cast<unsigned>((m_list.size()+Page-1)/Page));
        m_page=std::min(m_page,pages-1);
        m_count->setString(fmt::format("{} colores",m_list.size()).c_str());
        m_pageLabel->setString(fmt::format("{} / {}",m_page+1,pages).c_str());
        m_empty->setVisible(m_list.empty());
        m_previous.item->setEnabled(m_page>0);
        m_next.item->setEnabled(m_page+1<pages);
        paint(m_recent,m_filter==Filter::Recent?0x493268:skin::button,skin::bright,m_filter==Filter::Recent);
        paint(m_pinned,m_filter==Filter::Pinned?0x493268:skin::button,skin::bright,m_filter==Filter::Pinned);
        paint(m_favorites,m_filter==Filter::Favorites?0x493268:skin::button,skin::bright,m_filter==Filter::Favorites);
        for (unsigned i=0;i<Page;++i) {
            auto& cell=m_cells[i];
            auto at=m_page*Page+i;
            bool present=at<m_list.size();
            cell.chip.item->setVisible(present);
            cell.chip.item->setEnabled(present);
            if (!present) continue;
            auto const& entry=m_list[at];
            paint(cell.chip,skin::panel,skin::bright);
            skin::round(cell.chip.draw,5,8,18,24,4,entry.color.packed(),skin::dim,.45f);
            cell.chip.text->setString(hexColor(entry.color).c_str());
            cell.flags->setString(entry.has(Flag::Pin) && entry.has(Flag::Favorite)?"PIN + FAV":
                entry.has(Flag::Pin)?"FIJADO":entry.has(Flag::Favorite)?"FAVORITO":
                entry.source==picker::palette::Source::Game?"JUEGO":entry.source==picker::palette::Source::Windows?"WINDOWS":"MUESTRA");
        }
    }
    void onRecent(CCObject*) { m_filter=Filter::Recent; m_page=0; render(); }
    void onPinned(CCObject*) { m_filter=Filter::Pinned; m_page=0; render(); }
    void onFavorites(CCObject*) { m_filter=Filter::Favorites; m_page=0; render(); }
    void onPrevious(CCObject*) { if (m_page) --m_page; render(); }
    void onNext(CCObject*) { ++m_page; render(); }
    void onChoose(CCObject* sender) {
        auto at=m_page*Page+static_cast<unsigned>(static_cast<CCNode*>(sender)->getTag());
        if (at>=m_list.size()) return;
        if (m_picked) m_picked(m_list[at].color);
        onClose(sender);
    }
    bool init(std::function<void(RGB)> picked) {
        if (!prepare(Width,Height)) return false;
        m_picked=std::move(picked);
        skin::round(m_background,12,208,Width-24,42,9,skin::panel,skin::border,.45f);
        skin::round(m_background,12,15,Width-24,31,8,skin::panel,skin::border,.45f);
        label("Biblioteca de colores",25,235,16.f,skin::bright,true);
        label("ELIGE UNA MUESTRA PARA USARLA EN EL EDITOR",26,221,7.4f,skin::dim,true);
        chip("x",397,229,24,23,menu_selector(LibraryPanel::closeTap));
        m_recent=chip("Recientes",69,190,91,23,menu_selector(LibraryPanel::onRecent));
        m_pinned=chip("Fijados",165,190,89,23,menu_selector(LibraryPanel::onPinned));
        m_favorites=chip("Favoritos",260,190,89,23,menu_selector(LibraryPanel::onFavorites));
        m_count=label("",366,190,8.5f);
        m_empty=label("No hay colores en esta lista.",Width/2,111,11.f);
        for (unsigned i=0;i<Page;++i) {
            float x=52.f+(i%5)*82.f,y=153.f-(i/5)*43.f;
            auto item=chip("",x,y,77,38,menu_selector(LibraryPanel::onChoose));
            item.item->setTag(static_cast<int>(i));
            item.text->setPosition({49,24});
            item.text->setScale(.83f);
            auto flags=skin::label(item.draw->getParent(),"",49,12,6.4f,skin::dim);
            m_cells[i]={item,flags};
        }
        label("Fija o marca favoritos desde el panel de color.",27,31,8.5f,skin::dim,true);
        m_previous=chip("<",313,30,29,19,menu_selector(LibraryPanel::onPrevious));
        m_pageLabel=label("",351,30,8.1f);
        m_next=chip(">",390,30,29,19,menu_selector(LibraryPanel::onNext));
        render();
        return true;
    }
public:
    static bool open(std::function<void(RGB)> picked,std::function<void()> returned) {
        auto panel=new LibraryPanel;
        if (!panel->init(std::move(picked))) { delete panel; return false; }
        panel->autorelease();
        panel->setID("akiomae.color-picker/library");
        panel->m_return=std::move(returned);
        panel->activate();
        return true;
    }
};

class OptimizePanel final : public ChildPopup {
    static constexpr float Width=512,Height=296;
    static constexpr unsigned PreviewLimit=720;
    std::optional<picker::editor::Draft> m_draft;
    picker::opt::Plan m_plan;
    picker::preview::Viewport* m_view=nullptr;
    CCLabelTTF *m_counts=nullptr,*m_ratio=nullptr,*m_hint=nullptr,*m_zoom=nullptr;
    TextInput* m_input=nullptr;
    Slider* m_slider=nullptr;
    Chip m_original,m_result,m_create,m_reduce,m_visualMode;
    unsigned m_target=50;
    bool m_showResult=true,m_created=false,m_visual=false;
    std::function<void()> m_onCopied;

    void renderView(bool fit=false) {
        auto layer=picker::preview::editorLayer();
        bool proposal=m_showResult && m_draft->error.empty() && !m_created;
        auto items=proposal ? m_draft->previewFor(m_plan,PreviewLimit) : picker::preview::selected(layer,PreviewLimit);
        auto shown=m_view->show(std::move(items),layer?layer->m_effectManager:nullptr,fit);
        auto total=proposal ? m_plan.pieces.size() : m_created ? m_plan.pieces.size() : m_draft->selectionCount;
        if (shown<total && total>PreviewLimit)
            m_ratio->setString(fmt::format("{} menos  /  Vista parcial",m_plan.removed).c_str());
        m_zoom->setString(fmt::format("{}%",m_view->level()).c_str());
        paint(m_original,!m_showResult?0x493268:skin::button,skin::bright,!m_showResult);
        paint(m_result,m_showResult?0x493268:skin::button,skin::bright,m_showResult);
    }
    void recalculate(bool fit=false) {
        m_plan=m_draft->plan(m_target,m_visual);
        auto count=m_draft->selectionCount;
        bool valid=m_draft->error.empty();
        auto analyzed=count-m_draft->omitted;
        auto pct=analyzed ? 100.*m_plan.removed/analyzed : 0.;
        m_counts->setString(fmt::format("{}  >  {}",count,valid?std::to_string(m_plan.pieces.size()):"--").c_str());
        m_ratio->setString(fmt::format("{} menos  /  {:.1f}%",m_plan.removed,pct).c_str());
        auto hint=!valid?m_draft->error:!m_target?"Meta 0%: no se fusionaran objetos."
            :m_plan.visualMerges?fmt::format("{} ajuste(s) aproximado(s), solo de decoracion.",m_plan.visualMerges)
            :m_plan.removed?fmt::format("{} candidatas. Se conservan tipos, colores y hitboxes compatibles.",m_draft->eligible)
            :m_draft->eligible?"No hay una fusion para esta meta y modo. Puedes copiar sin fusionar."
                :"Las piezas no se pueden fusionar sin cambiar su dibujo o comportamiento.";
        if (valid && m_draft->omitted) hint+=fmt::format(" Se omiten {} triggers.",m_draft->omitted);
        bounded(m_hint,hint,476);
        bool available=valid && !m_plan.pieces.empty() && !m_created;
        m_create.item->setEnabled(available);
        m_reduce.item->setEnabled(available && m_plan.removed>0);
        paint(m_reduce,available && m_plan.removed?skin::lavender:skin::button,available && m_plan.removed?skin::surface:skin::dim);
        paint(m_create,skin::button,available?skin::bright:skin::dim);
        paint(m_visualMode,m_visual?0x493268:skin::button,skin::bright,m_visual);
        m_visualMode.text->setString(m_visual?"Modo: ajuste visual":"Modo: fiel");
        renderView(fit);
    }
    void onSlider(CCObject*) {
        if (m_created) return;
        m_target=static_cast<unsigned>(std::lround(std::clamp(m_slider->getValue(),0.f,1.f)*100.f));
        m_input->setString(std::to_string(m_target).c_str());
        recalculate();
    }
    void onInput(std::string const& value) {
        if (m_created || value.empty()) return;
        unsigned target=0;
        auto parsed=std::from_chars(value.data(),value.data()+value.size(),target);
        if (parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size()) return;
        m_target=std::min(target,100u);
        if (target!=m_target) m_input->setString(std::to_string(m_target).c_str());
        m_slider->setValue(float(m_target)/100.f);
        recalculate();
    }
    void onOriginal(CCObject*) { if (!m_created) { m_showResult=false; renderView(); } }
    void onResult(CCObject*) { if (!m_created && m_draft->error.empty()) { m_showResult=true; renderView(); } }
    void onPlus(CCObject*) { m_view->zoom(1.3f); m_zoom->setString(fmt::format("{}%",m_view->level()).c_str()); }
    void onMinus(CCObject*) { m_view->zoom(1.f/1.3f); m_zoom->setString(fmt::format("{}%",m_view->level()).c_str()); }
    void onFit(CCObject*) { m_view->resetZoom(); m_zoom->setString("100%"); }
    void onVisual(CCObject*) {
        if (m_created) return;
        m_visual=!m_visual;
        m_showResult=m_draft->error.empty();
        recalculate();
    }
    void commit(bool copy) {
        if (m_created || m_plan.pieces.empty()) return;
        auto result=m_draft->commit(m_plan,copy);
        if (!result) {
            bounded(m_hint,"No se pudo aplicar el plan. Se conservaron los objetos originales.",476);
            return;
        }
        m_created=true;
        m_create.item->setEnabled(false);
        m_reduce.item->setEnabled(false);
        m_input->setEnabled(false);
        m_slider->disableSlider();
        m_original.item->setEnabled(false);
        m_result.item->setEnabled(false);
        m_visualMode.item->setEnabled(false);
        paint(m_create,skin::panel,copy?skin::mint:skin::dim);
        paint(m_reduce,skin::panel,copy?skin::dim:skin::mint);
        Mod::get()->setSavedValue<int64_t>("optimization-target",static_cast<int64_t>(m_target));
        renderView(true);
        bounded(m_hint,copy ? fmt::format("Copia a la derecha: +{} objetos. El original sigue ahi. Ctrl+Z deshace.",result->created)
            :fmt::format("{} objetos menos en el nivel. Ctrl+Z revierte en {} paso(s).",
                result->removed-result->created,result->created?2:1),476);
        if (m_onCopied) m_onCopied();
        m_draft.reset();
    }
    void onCreate(CCObject*) { commit(true); }
    void onReduce(CCObject*) { if (m_plan.removed) commit(false); }
    bool init(std::function<void()> copied) {
        if (!prepare(Width,Height)) return false;
        m_onCopied=std::move(copied);
        m_draft.emplace(picker::preview::editorLayer());
        m_showResult=m_draft->error.empty();
        m_target=static_cast<unsigned>(std::clamp<int64_t>(Mod::get()->getSavedValue<int64_t>("optimization-target",50),0,100));
        skin::round(m_background,12,242,488,42,9,skin::panel,skin::border,.45f);
        skin::round(m_background,12,51,200,184,9,skin::panel,skin::border,.45f);
        skin::round(m_background,220,51,280,184,9,0x181425,skin::border,.45f);
        skin::round(m_background,12,11,488,31,8,skin::panel,skin::border,.45f);
        label("Optimizar dibujo",24,268,17.f,skin::bright,true);
        label("REDUCE EN EL LUGAR  /  O CREA UNA COPIA APARTE",25,253,7.7f,skin::mint,true);
        chip("x",480,263,24,23,menu_selector(OptimizePanel::closeTap));
        label("META DE REDUCCION",25,218,8.2f,skin::dim,true);
        label("%",185,191,9.5f,skin::bright);
        m_input=TextInput::create(43.f,"50","chatFont.fnt");
        if (!m_input) return false;
        m_input->setPosition({151,191});
        m_input->setFilter("0123456789");
        m_input->setMaxCharCount(3);
        m_input->setString(std::to_string(m_target).c_str());
        m_input->setCallback([this](std::string const& value){onInput(value);});
        m_mainLayer->addChild(m_input,1);
        m_slider=Slider::create(this,menu_selector(OptimizePanel::onSlider),.8f);
        if (!m_slider) return false;
        m_slider->setPosition({111,166});
        m_slider->setValue(float(m_target)/100.f);
        m_slider->setLiveDragging(false);
        m_mainLayer->addChild(m_slider,1);
        m_visualMode=chip("",111,139,167,21,menu_selector(OptimizePanel::onVisual));
        label("OBJETOS ANTES Y DESPUES",25,119,7.8f,skin::dim,true);
        m_counts=label("",25,103,18.f,skin::bright,true);
        m_ratio=label("",25,88,8.f,skin::mint,true);
        m_reduce=chip("Reducir",70,69,86,22,menu_selector(OptimizePanel::onReduce));
        m_create=chip("Crear copia",156,69,80,22,menu_selector(OptimizePanel::onCreate));
        m_original=chip("Original",271,220,83,20,menu_selector(OptimizePanel::onOriginal));
        m_result=chip("Resultado",363,220,89,20,menu_selector(OptimizePanel::onResult));
        m_view=picker::preview::Viewport::create({268,122});
        if (!m_view) return false;
        m_view->setPosition({226,78});
        m_mainLayer->addChild(m_view);
        chip("-",268,64,23,17,menu_selector(OptimizePanel::onMinus));
        m_zoom=label("",320,64,7.9f);
        chip("+",369,64,23,17,menu_selector(OptimizePanel::onPlus));
        chip("Ajustar",448,64,71,17,menu_selector(OptimizePanel::onFit));
        m_hint=label("",24,27,9.f,skin::dim,true);
        recalculate(true);
        return true;
    }
public:
    static bool open(std::function<void()> onCopied,std::function<void()> returned) {
        auto panel=new OptimizePanel;
        if (!panel->init(std::move(onCopied))) { delete panel; return false; }
        panel->autorelease();
        panel->setID("akiomae.color-picker/optimizer");
        panel->m_return=std::move(returned);
        panel->activate();
        return true;
    }
};

class PickerPanel final : public StudioPopup {
    static constexpr float Width=532,Height=300;
    static constexpr unsigned PreviewLimit=720;
    enum class Capture { None, Game, Desktop };
    static inline PickerPanel* s_open=nullptr;
    Capture m_capture=Capture::None;
    Mode m_mode=Mode::Channel;
    Part m_part=Part::Base;
    std::optional<RGB> m_sample;
    CCDrawNode* m_swatch=nullptr;
    picker::preview::Viewport* m_view=nullptr;
    CCLabelTTF *m_hex=nullptr,*m_rgb=nullptr,*m_description=nullptr,*m_summary=nullptr,*m_status=nullptr;
    CCLabelTTF *m_zoom=nullptr,*m_previewHelp=nullptr,*m_previewEmpty=nullptr;
    Chip m_channel,m_hsv,m_base,m_detail,m_apply,m_undo,m_copy,m_pin,m_favorite,m_optimize;

    static LevelEditorLayer* currentEditor() { return picker::preview::editorLayer(); }
    std::string hex() const { return m_sample?hexColor(*m_sample):"#------"; }
    void status(std::string const& text,unsigned color=skin::dim) {
        bounded(m_status,text,338);
        m_status->setColor(picker::editor::native(RGB::fromPacked(color)));
    }
    void updatePreview(bool fit=false) {
        auto layer=currentEditor();
        auto objects=layer?layer->m_editorUI->getSelectedObjects():nullptr;
        auto count=objects?objects->count():0;
        auto render=picker::preview::selected(layer,PreviewLimit);
        auto shown=m_view->show(std::move(render),layer?layer->m_effectManager:nullptr,fit);
        m_previewEmpty->setVisible(shown==0);
        bounded(m_previewEmpty,count?"No hay sprites compatibles.":layer?"Selecciona objetos y vuelve a abrir el panel.":"Disponible dentro del editor.",225);
        m_previewHelp->setString(shown<count?fmt::format("Vista parcial: {} / {}",shown,count).c_str():"Arrastra para mover");
        m_zoom->setString(fmt::format("{}%",m_view->level()).c_str());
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
        m_summary->setString(ui ? fmt::format("{} seleccionados",count).c_str() : "Sin editor");
        bounded(m_description,m_mode==Mode::Channel ? "Canal libre para los objetos elegidos."
            : "Ajusta el HSV; mantiene el canal.",214);
        m_hex->setString(hex().c_str());
        m_rgb->setString(m_sample?fmt::format("RGB  {} / {} / {}",m_sample->r,m_sample->g,m_sample->b).c_str()
            :"Sin color");
        m_swatch->clear();
        skin::round(m_swatch,23,172,55,49,8,m_sample?m_sample->packed():skin::button,skin::dim,.6f);
        if (!m_sample) skin::eyedropper(m_swatch,50,197,1.62f,skin::lavender);
        bool canApply=m_sample && count;
        bool canUndo=colorEdit().canUndo(editor);
        auto remembered=m_sample?colors().get(*m_sample):nullptr;
        bool pinned=remembered && remembered->has(picker::palette::Flag::Pin);
        bool favorite=remembered && remembered->has(picker::palette::Flag::Favorite);
        m_apply.item->setEnabled(canApply);
        m_undo.item->setEnabled(canUndo);
        m_copy.item->setEnabled(m_sample.has_value());
        m_pin.item->setEnabled(m_sample.has_value());
        m_favorite.item->setEnabled(m_sample.has_value());
        m_optimize.item->setEnabled(count>=2);
        paint(m_apply,canApply?skin::lavender:skin::button,canApply?skin::surface:skin::dim);
        paint(m_undo,skin::panel,canUndo?skin::bright:skin::dim);
        paint(m_copy,skin::button,m_sample?skin::bright:skin::dim);
        paint(m_pin,pinned?0x493268:skin::button,m_sample?skin::bright:skin::dim,pinned);
        paint(m_favorite,favorite?0x493268:skin::button,m_sample?skin::bright:skin::dim,favorite);
        paint(m_optimize,skin::button,count>=2?skin::mint:skin::dim);
        m_pin.text->setString(pinned?"Fijado":"Fijar");
        m_favorite.text->setString(favorite?"Favorito":"Favorito +");
    }
    void finish(Result result) {
        auto before=m_capture;
        if (m_capture==Capture::Game) gamePick().reset();
        m_capture=Capture::None;
        unschedule(schedule_selector(PickerPanel::poll));
        setVisible(true);
        if (result.state==State::Selected) {
            m_sample=result.color;
            colors().record(result.color,before==Capture::Game?picker::palette::Source::Game:picker::palette::Source::Windows);
            saveCatalog();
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
        auto lens=Mod::get()->getSettingValue<bool>("picker-loupe");
        bool started=capture==Capture::Game ? gamePick().begin(window,lens) : desktopPick().begin(window,lens);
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
    void flag(picker::palette::Flag mode) {
        if (!m_sample) return;
        if (!colors().toggle(*m_sample,mode)) {
            status("Biblioteca llena: desafija un color o quitalo de favoritos.",skin::warn);
            return;
        }
        saveCatalog();
        auto entry=colors().get(*m_sample);
        bool set=entry && entry->has(mode);
        status(mode==picker::palette::Flag::Pin?(set?"Color fijado.":"Color desfijado."):
            (set?"Guardado en favoritos.":"Quitado de favoritos."),skin::mint);
        refresh();
    }
    void onPin(CCObject*) { flag(picker::palette::Flag::Pin); }
    void onFavorite(CCObject*) { flag(picker::palette::Flag::Favorite); }
    void hidePreview(bool hide) {
        m_view->setVisible(!hide);
        m_view->setTouchEnabled(!hide);
    }
    void onLibrary(CCObject*) {
        if (LibraryPanel::open([this](RGB color) {
            if (s_open!=this) return;
            m_sample=color;
            Mod::get()->setSavedValue<int64_t>("last-rgb",static_cast<int64_t>(color.packed()));
            status("Muestra recuperada de la biblioteca.",skin::mint);
            refresh();
        },[this] { if (s_open==this) hidePreview(false); })) hidePreview(true);
    }
    void onOptimize(CCObject*) {
        if (OptimizePanel::open([this] {
            if (s_open!=this) return;
            refresh();
            updatePreview(true);
            status("El resultado quedo seleccionado en el editor.",skin::mint);
        },[this] { if (s_open==this) hidePreview(false); })) hidePreview(true);
    }
    void onPlus(CCObject*) { m_view->zoom(1.3f); m_zoom->setString(fmt::format("{}%",m_view->level()).c_str()); }
    void onMinus(CCObject*) { m_view->zoom(1.f/1.3f); m_zoom->setString(fmt::format("{}%",m_view->level()).c_str()); }
    void onFit(CCObject*) { m_view->resetZoom(); m_zoom->setString("100%"); }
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
        updatePreview();
    }
    void onUndo(CCObject*) {
        if (auto layer=currentEditor()) {
            auto count=colorEdit().undo(layer->m_editorUI,layer);
            status(count?fmt::format("Ultimo ajuste revertido en {} objetos.",count):"No quedan objetos para revertir.",skin::mint);
            refresh();
            updatePreview();
        }
    }
    bool init() override {
        if (!prepare(Width,Height)) return false;
        skin::round(m_background,12,247,508,41,9,skin::panel,skin::border,.45f);
        skin::round(m_background,12,55,240,184,9,skin::panel,skin::border,.45f);
        skin::round(m_background,260,55,260,184,9,0x181425,skin::border,.45f);
        skin::round(m_background,12,11,508,35,8,skin::panel,skin::border,.45f);
        skin::round(m_background,22,255,24,24,6,0x4A3365,skin::border,.3f);
        skin::eyedropper(m_background,34,267,1.f,skin::lavender);
        label("Color Picker",54,273,15.f,skin::bright,true);
        label("GOTEROS  /  EDITOR DE GEOMETRY DASH",55,259,7.1f,skin::dim,true);
        chip("Biblioteca",337,267,84,23,menu_selector(PickerPanel::onLibrary));
        m_optimize=chip("Optimizar",427,267,83,23,menu_selector(PickerPanel::onOptimize));
        chip("x",494,267,23,23,menu_selector(PickerPanel::closeTap));
        label("Vista de la seleccion",273,225,11.2f,skin::bright,true);
        m_summary=label("",506,225,7.8f);
        m_summary->setAnchorPoint({1,.5f});
        m_swatch=CCDrawNode::create();
        m_mainLayer->addChild(m_swatch,-1);
        m_hex=label("",88,204,21.f,skin::bright,true);
        m_rgb=label("",89,185,8.9f,skin::dim,true);
        chip("Gotero del juego",77,153,109,24,menu_selector(PickerPanel::onGame),skin::lavender);
        chip("Gotero Windows",187,153,106,24,menu_selector(PickerPanel::onDesktop),skin::mint);
        m_copy=chip("Copiar HEX",61,125,76,20,menu_selector(PickerPanel::onCopy));
        m_pin=chip("Fijar",131,125,56,20,menu_selector(PickerPanel::onPin));
        m_favorite=chip("Favorito +",203,125,74,20,menu_selector(PickerPanel::onFavorite));
        label("MODO",23,105,7.3f,skin::dim,true);
        label("PARTE",142,105,7.3f,skin::dim,true);
        m_channel=chip("Canal RGB",54,89,62,20,menu_selector(PickerPanel::onChannel));
        m_hsv=chip("HSV",111,89,43,20,menu_selector(PickerPanel::onHSV));
        m_base=chip("Base",163,89,45,20,menu_selector(PickerPanel::onBase));
        m_detail=chip("Detalle",215,89,50,20,menu_selector(PickerPanel::onDetail));
        m_description=label("",23,67,8.3f,skin::dim,true);
        m_view=picker::preview::Viewport::create({244,125});
        if (!m_view) return false;
        m_view->setPosition({268,84});
        m_mainLayer->addChild(m_view);
        m_previewEmpty=label("",390,148,9.1f,skin::dim);
        m_previewHelp=label("",274,72,7.5f,skin::dim,true);
        chip("-",390,71,20,17,menu_selector(PickerPanel::onMinus));
        m_zoom=label("",418,71,7.4f);
        chip("+",446,71,20,17,menu_selector(PickerPanel::onPlus));
        chip("Ajustar",488,71,50,17,menu_selector(PickerPanel::onFit));
        m_status=label("",22,29,8.6f,skin::dim,true);
        m_undo=chip("Revertir",399,29,61,21,menu_selector(PickerPanel::onUndo));
        m_apply=chip("Aplicar",475,29,75,21,menu_selector(PickerPanel::onApply));
        auto stored=Mod::get()->getSavedValue<int64_t>("last-rgb",-1);
        if (stored>=0 && stored<=0xFFFFFF) {
            m_sample=RGB::fromPacked(static_cast<unsigned>(stored));
            if (!colors().get(*m_sample)) { colors().record(*m_sample,picker::palette::Source::Unknown); saveCatalog(); }
        }
        status("Clic para tomar el color. Esc cancela el gotero.");
        refresh();
        updatePreview(true);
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
    static bool isOpen() { return s_open!=nullptr; }
    static bool toggle() {
        if (ChildPopup::closeIfOpen()) return true;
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
#include "StudioUi.inl"
#include "ToolsDock.inl"
}

class $modify(PickerRenderHook,CCEGLView) {
    void swapBuffers() {
        if (gamePicker && gamePicker->pending()) {
            if (auto dc=wglGetCurrentDC()) gamePicker->frame(picker::win::topWindow(WindowFromDC(dc)),readGamePixel);
        }
        CCEGLView::swapBuffers();
    }
};

class $modify(PickerEditorHook,EditorUI) {
    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;
        colorEdit().clear();
        picker::studio::Recorder::install(this);
        picker::studio::Transport::install(this);
        EditorToolsDock::install(this);
        return true;
    }
#if GEODE_COMP_GD_VERSION == 22081
    void scrollWheel(float y,float x) {
        if (auto t=picker::studio::Transport::from(m_editorLayer);t && t->wheel(y)) return;
        EditorUI::scrollWheel(y,x);
    }
#else
    bool scrollWheel(float y,float x) {
        if (auto t=picker::studio::Transport::from(m_editorLayer);t && t->wheel(y)) return true;
        return EditorUI::scrollWheel(y,x);
    }
#endif
    void onPlayback(CCObject* sender) {
        if (auto t=picker::studio::Transport::from(m_editorLayer)) t->resetMusic(true);
        EditorUI::onPlayback(sender);
    }
    void onPlaytest(CCObject* sender) {
        if (auto t=picker::studio::Transport::from(m_editorLayer)) t->resetMusic(true);
        EditorUI::onPlaytest(sender);
    }
    void showUI(bool visible) {
        auto t=picker::studio::Transport::from(m_editorLayer);
        EditorUI::showUI(visible || (t && t->previewing()));
    }
    void undoLastAction(CCObject* sender) {
        EditorUI::undoLastAction(sender);
        picker::props::Overlay::changed(m_editorLayer);
    }
    void redoLastAction(CCObject* sender) {
        EditorUI::redoLastAction(sender);
        picker::props::Overlay::changed(m_editorLayer);
    }
};

class $modify(EditorToolsGrid,DrawGridLayer) {
    void update(float dt) {
        auto transport=picker::studio::Transport::from(m_editorLayer);
        if (!transport || !transport->freeze(this)) {DrawGridLayer::update(dt);return;}
        DrawGridLayer::update(0.f);
        transport->freeze(this);
    }
};

class $modify(EditorToolsScroll,CCMouseDispatcher) {
    bool dispatchScrollMSG(float y,float x) {
        if (auto transport=picker::studio::Transport::from(LevelEditorLayer::get());transport && transport->locked() && transport->wheel(y))
            return true;
        return CCMouseDispatcher::dispatchScrollMSG(y,x);
    }
};

class $modify(EditorToolsCamera,GJBaseGameLayer) {
    using CollisionObjects=decltype(GJBaseGameLayer::m_calcNonEffectObjects);
    picker::studio::Transport* editorTransport() {
        auto editor=LevelEditorLayer::get();
        return static_cast<GJBaseGameLayer*>(editor)==static_cast<GJBaseGameLayer*>(this)?picker::studio::Transport::from(editor):nullptr;
    }
    void updateCamera(float dt) {
        auto transport=editorTransport();
        if (transport && transport->locked()) transport->forgetOffsets();
        GJBaseGameLayer::updateCamera(dt);
        if (transport && transport->locked()) transport->paintCamera();
    }
    void preUpdateVisibility(float dt) {
        if (auto transport=editorTransport();transport && transport->locked()) {
            transport->visibilityFromCamera([&] {GJBaseGameLayer::preUpdateVisibility(dt);});
            return;
        }
        GJBaseGameLayer::preUpdateVisibility(dt);
    }
    int checkCollisions(PlayerObject* player,float dt,bool ignoreDamage) {
        if (auto transport=editorTransport();transport && transport->previewPlayer(player)) {
            transport->constrainPreview(player);
            auto result=GJBaseGameLayer::checkCollisions(player,dt,true);
            transport->constrainPreview(player);
            return result;
        }
        return GJBaseGameLayer::checkCollisions(player,dt,ignoreDamage);
    }
    void collisionCheckObjects(PlayerObject* player,CollisionObjects* objects,int count,float dt) {
        auto transport=editorTransport();
        if (!transport || !transport->previewPlayer(player)) {GJBaseGameLayer::collisionCheckObjects(player,objects,count,dt);return;}
        if (!objects || count<1) return;
        CollisionObjects safe;
        for (std::size_t i=0;i<std::min(objects->size(),static_cast<std::size_t>(count));++i) {
            auto obj=(*objects)[i];
            if (!obj) continue;
            auto type=obj->getType();
            if (type==GameObjectType::Modifier || type==GameObjectType::EnterEffectObject || obj->isSpeedObject()) safe.push_back(obj);
        }
        if (!safe.empty()) GJBaseGameLayer::collisionCheckObjects(player,&safe,static_cast<int>(safe.size()),dt);
    }
    void handleButton(bool down,int button,bool first) {
        if (auto transport=editorTransport();transport && transport->previewing()) return;
        GJBaseGameLayer::handleButton(down,button,first);
    }
};

class $modify(EditorToolsPlayer,PlayerObject) {
    void playerDestroyed(bool noEffects) {
        if (auto transport=picker::studio::Transport::from(LevelEditorLayer::get());transport && transport->previewPlayer(this)) return;
        PlayerObject::playerDestroyed(noEffects);
    }
};

class $modify(EditorToolsLayer,LevelEditorLayer) {
    bool init(GJGameLevel* level,bool noUI) {
        if (!LevelEditorLayer::init(level,noUI)) return false;
        if (!noUI) picker::props::Overlay::sync(this);
        return true;
    }
    void removeObject(GameObject* obj,bool noUndo) {
        picker::props::Overlay::deleted(this,obj);
        LevelEditorLayer::removeObject(obj,noUndo);
    }
    CCArray* createObjectsFromString(picker::studio::NativeString const& text,bool noUndo,bool noLimit) {
        auto objects=LevelEditorLayer::createObjectsFromString(text,noUndo,noLimit);
        if (objects && objects->count()) picker::props::Overlay::changed(this);
        return objects;
    }
    void onStopPlaytest() {
        auto t=picker::studio::Transport::from(this);
        if (t) t->beforeStop();
        LevelEditorLayer::onStopPlaytest();
        if (t) t->afterStop();
    }
};

class $modify(EditorToolsLocalPlay,PlayLayer) {
#if GEODE_COMP_GD_VERSION == 22081
    bool init(GJGameLevel* level,bool useReplay,bool dontCreateObjects) {
        if (!PlayLayer::init(level,useReplay,dontCreateObjects)) return false;
#else
    bool init(GJGameLevel* level,bool dontCreateObjects) {
        if (!PlayLayer::init(level,dontCreateObjects)) return false;
#endif
        if (!dontCreateObjects) picker::props::Overlay::sync(this);
        return true;
    }
};

$on_mod(Loaded) {
    listenForKeybindSettingPresses("open-picker",[](Keybind const&,bool down,bool repeat,double) {
        if (!down || repeat) return false;
        return tools_ui::Hub::toggle();
    });
    listenForKeybindSettingPresses("capture-pose",[](Keybind const&,bool down,bool repeat,double) {
        if (!down || repeat || ChildPopup::isOpen() || PickerPanel::isOpen()) return false;
        return EditorToolsDock::captureHere(picker::preview::editorLayer());
    });
}

$on_game(Exiting) {
    if (gamePicker) gamePicker->reset();
    if (desktopPicker) desktopPicker->stop();
    colorEdit().clear();
}
