#pragma once

#include "EditorRecorder.hpp"
#include <Geode/binding/DrawGridLayer.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/fmod/fmod.hpp>
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

namespace picker::studio {
class Transport final : public CCNode {
    EditorUI* m_ui=nullptr;
    bool m_locked=false,m_musicPaused=false,m_dragging=false;
    HWND m_wheelWindow=nullptr;
    CCPoint m_drag {0,0},m_position {0,0};
    float m_zoom=1.f,m_musicTime=0,m_playbackTime=0;
    FMOD::Channel* m_channel=nullptr;
    FMOD::Sound* m_sound=nullptr;
    FMOD::ChannelGroup* m_group=nullptr;
    bool m_wasPaused=false;
    struct View { CCPoint position; float sx,sy,rx,ry; };
    std::array<CCLayer*,3> m_layers {};
    std::array<View,3> m_before {};
    bool m_hasOriginal=false;
    static constexpr UINT_PTR wheelId=0xA710C011;

    static LRESULT CALLBACK wheelInput(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) {
        auto& self=*reinterpret_cast<Transport*>(ref);
        if (message==WM_MOUSEWHEEL && self.wheel(-float(GET_WHEEL_DELTA_WPARAM(w))/WHEEL_DELTA)) return 0;
        if (message==WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd,wheelInput,id);
            self.m_wheelWindow=nullptr;
        }
        return DefSubclassProc(hwnd,message,w,l);
    }
    void unbindWheel() {
        if (m_wheelWindow) RemoveWindowSubclass(m_wheelWindow,wheelInput,wheelId);
        m_wheelWindow=nullptr;
    }
    void bindWheel() {
        auto window=GetForegroundWindow();
        if (window && GetWindowThreadProcessId(window,nullptr)==GetCurrentThreadId() &&
            SetWindowSubclass(window,wheelInput,wheelId,reinterpret_cast<DWORD_PTR>(this))) m_wheelWindow=window;
    }

    static bool foreground() {
        DWORD pid=0;
        if (auto front=GetForegroundWindow()) GetWindowThreadProcessId(front,&pid);
        return pid==GetCurrentProcessId();
    }
    bool sameSound() const {
        FMOD::Sound* playing=nullptr;
        return m_channel && m_sound && m_channel->getCurrentSound(&playing)==FMOD_OK && playing==m_sound;
    }
public:
    static Transport* install(EditorUI* ui) {
        auto node=new Transport;
        if (!node->init()) {delete node;return nullptr;}
        node->m_ui=ui;
        node->setID("akiomae.color-picker/transport");
        ui->addChild(node);
        node->release();
        return node;
    }
    static Transport* from(LevelEditorLayer* layer) {
        auto ui=layer?layer->m_editorUI:nullptr;
        return ui?static_cast<Transport*>(ui->getChildByID("akiomae.color-picker/transport")):nullptr;
    }
    LevelEditorLayer* layer() const {return m_ui?m_ui->m_editorLayer:nullptr;}
    bool locked() const {return m_locked;}
    bool testing() const {return layer() && layer()->m_playbackMode!=PlaybackMode::Not;}
    bool musicPaused() const {return m_musicPaused;}
    void forgetOffsets() {
        if (m_hasOriginal) {
            for (std::size_t i=0;i<m_layers.size();++i) if (auto node=m_layers[i]) {
                auto const& state=m_before[i];
                node->setPosition(state.position);
                node->setScaleX(state.sx);node->setScaleY(state.sy);
                node->setRotationX(state.rx);node->setRotationY(state.ry);
            }
        }
        m_hasOriginal=false;
    }
    void paintCamera() {
        auto editor=layer();
        if (!m_locked || !editor || !editor->m_objectLayer || !testing()) return;
        if (!m_hasOriginal) {
            m_layers={editor->m_objectLayer,editor->m_inShaderObjectLayer,editor->m_aboveShaderObjectLayer};
            for (std::size_t i=0;i<m_layers.size();++i) if (auto node=m_layers[i])
                m_before[i]={node->getPosition(),node->getScaleX(),node->getScaleY(),node->getRotationX(),node->getRotationY()};
            m_hasOriginal=true;
        }
        for (auto node:m_layers) if (node && node->getParent()==editor->m_objectLayer->getParent()) {
            node->setPosition(m_position);
            node->setScale(m_zoom);
            node->setRotation(0.f);
        }
    }
    void unlock() { unbindWheel();forgetOffsets();m_locked=false;m_dragging=false; }
    bool toggleCamera() {
        if (m_locked) {unlock();return false;}
        auto editor=layer();
        if (!testing() || !editor->m_objectLayer) return false;
        auto node=editor->m_objectLayer;
        auto size=CCDirector::sharedDirector()->getWinSize();
        auto center=node->convertToNodeSpace({size.width/2,size.height/2});
        m_zoom=std::clamp(std::abs(node->getScaleX()),.08f,6.f);
        auto pos=node->getParent()?node->getParent()->convertToNodeSpace({size.width/2,size.height/2}):CCPoint{size.width/2,size.height/2};
        m_position=CCPoint{pos.x-center.x*m_zoom,pos.y-center.y*m_zoom};
        m_locked=true;bindWheel();paintCamera();
        return true;
    }
    void pointer(float delta) {
        if (!testing()) { if (m_locked) unlock(); return; }
        if (!m_locked || !layer()->m_objectLayer || !foreground()) {m_dragging=false;return;}
        auto parent=layer()->m_objectLayer->getParent();
        auto mouse=geode::cocos::getMousePos();
        if (parent) mouse=parent->convertToNodeSpace(mouse);
        bool down=(GetAsyncKeyState(VK_MBUTTON)&0x8000)!=0;
        if (down && m_dragging) m_position=CCPoint{m_position.x+mouse.x-m_drag.x,m_position.y+mouse.y-m_drag.y};
        auto step=std::clamp(delta,0.f,.1f)*330.f;
        // Use Ctrl+arrows as an alternative to middle-drag.
        if (GetAsyncKeyState(VK_CONTROL)&0x8000) {
            if (GetAsyncKeyState(VK_LEFT)&0x8000) m_position.x+=step;
            if (GetAsyncKeyState(VK_RIGHT)&0x8000) m_position.x-=step;
            if (GetAsyncKeyState(VK_DOWN)&0x8000) m_position.y+=step;
            if (GetAsyncKeyState(VK_UP)&0x8000) m_position.y-=step;
        }
        m_drag=mouse;
        m_dragging=down;
        paintCamera();
    }
    bool wheel(float y) {
        if (!m_locked || !testing() || !layer()->m_objectLayer || !std::isfinite(y) || y==0.f) return false;
        auto parent=layer()->m_objectLayer->getParent();
        auto mouse=geode::cocos::getMousePos();
        if (parent) mouse=parent->convertToNodeSpace(mouse);
        auto next=std::clamp(m_zoom*std::exp(std::clamp(-y*.11f,-.36f,.36f)),.08f,6.f);
        auto ratio=next/m_zoom;
        m_position=CCPoint{mouse.x+(m_position.x-mouse.x)*ratio,mouse.y+(m_position.y-mouse.y)*ratio};
        m_zoom=next;
        paintCamera();
        return true;
    }
    void resetMusic(bool resume) {
        if (m_musicPaused && resume && !m_wasPaused) {
            if (sameSound()) m_channel->setPaused(false);
            if (m_group) m_group->setPaused(false);
        }
        m_musicPaused=false;
        m_channel=nullptr;m_sound=nullptr;m_group=nullptr;
    }
    bool toggleMusic() {
        if (m_musicPaused) {resetMusic(true);return true;}
        auto editor=layer();
        if (!editor || !m_ui->m_isPlayingMusic || testing() || !editor->m_drawGridLayer) return false;
        auto audio=FMODAudioEngine::sharedEngine();
        if (!audio) return false;
        bool prior=false;
        if (auto channel=audio->getActiveMusicChannel(0)) {
            FMOD::Sound* song=nullptr;
            if (channel->getCurrentSound(&song)!=FMOD_OK || !song || channel->getPaused(&prior)!=FMOD_OK ||
                channel->setPaused(true)!=FMOD_OK) return false;
            m_sound=song; m_channel=channel;
        } else {
            auto group=audio->m_backgroundMusicChannel;
            if (!group || group->getPaused(&prior)!=FMOD_OK || group->setPaused(true)!=FMOD_OK) return false;
            m_group=group;
        }
        m_wasPaused=prior;
        m_musicTime=editor->m_drawGridLayer->m_musicTime;
        m_playbackTime=editor->m_drawGridLayer->m_playbackTime;
        m_musicPaused=true;
        return true;
    }
    bool freeze(DrawGridLayer* grid) {
        if (!m_musicPaused || layer()->m_drawGridLayer!=grid) return false;
        if (!m_ui->m_isPlayingMusic || testing()) {resetMusic(true);return false;}
        grid->m_musicTime=m_musicTime;
        grid->m_playbackTime=m_playbackTime;
        return true;
    }
    void onExit() override {
        // Parent game layers can already be tearing down here.
        m_hasOriginal=false;
        m_locked=false;
        unbindWheel();
        resetMusic(true);
        CCNode::onExit();
    }
};
}
