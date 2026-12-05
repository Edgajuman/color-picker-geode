#pragma once

#include "EditorRecorder.hpp"
#include <Geode/binding/DrawGridLayer.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/LevelSettingsObject.hpp>
#include <Geode/binding/StartPosObject.hpp>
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
    struct PreviewState {
        View view;
        bool mode,shaders,particles,animations;
    };
    std::optional<PreviewState> m_previewState;
    CCDrawNode* m_previewLine=nullptr;
    bool m_preview=false;
    std::optional<float> m_previewY;
    float m_previewEnd=0.f,m_previewTail=0.f;
    static constexpr UINT_PTR wheelId=0xA710C011;

    static LRESULT CALLBACK wheelInput(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) {
        auto& self=*reinterpret_cast<Transport*>(ref);
        if (message==WM_MOUSEWHEEL && self.wheel(-float(GET_WHEEL_DELTA_WPARAM(w))/WHEEL_DELTA)) return 0;
        if (message==WM_KEYDOWN && (GetKeyState(VK_CONTROL)&0x8000)) {
            if ((w==VK_ADD || w==VK_OEM_PLUS) && self.zoomCenter(true)) return 0;
            if ((w==VK_SUBTRACT || w==VK_OEM_MINUS) && self.zoomCenter(false)) return 0;
        }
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
    bool zoomAt(float ticks,CCPoint screenPoint) {
        if (!m_locked || !testing() || !layer()->m_objectLayer || !std::isfinite(ticks) || ticks==0.f) return false;
        auto parent=layer()->m_objectLayer->getParent();
        auto anchor=parent?parent->convertToNodeSpace(screenPoint):screenPoint;
        auto next=std::clamp(m_zoom*std::exp(std::clamp(ticks*.15f,-.6f,.6f)),.08f,6.f);
        auto ratio=next/m_zoom;
        m_position=CCPoint{anchor.x+(m_position.x-anchor.x)*ratio,anchor.y+(m_position.y-anchor.y)*ratio};
        m_zoom=next;
        paintCamera();refreshPausedView();
        return true;
    }
    void refreshPausedView() {
        if (auto editor=layer();editor && editor->m_playbackMode==PlaybackMode::Paused) editor->updateVisibility(0.f);
    }
    bool captureCameraTransform() {
        auto editor=layer();
        auto node=editor?editor->m_objectLayer:nullptr;
        if (!node) return false;
        auto size=CCDirector::sharedDirector()->getWinSize();
        auto canvas=CCPoint{size.width*.5f,size.height*.5f};
        auto center=node->convertToNodeSpace(canvas);
        if (node->getParent()) canvas=node->getParent()->convertToNodeSpace(canvas);
        m_zoom=std::clamp(std::abs(node->getScaleX()),.08f,6.f);
        m_position=CCPoint{canvas.x-center.x*m_zoom,canvas.y-center.y*m_zoom};
        return true;
    }
    void hidePreviewPlayers() {
        if (!m_preview || !layer()) return;
        for (auto p:{layer()->m_player1,layer()->m_player2}) if (p && (p->isVisible() || !p->m_isHidden)) {
            p->toggleVisibility(false);
            p->setVisible(false);
        }
    }
public:
    static Transport* install(EditorUI* ui) {
        auto node=new Transport;
        if (!node->init()) {delete node;return nullptr;}
        node->m_ui=ui;
        node->setID("akiomae.color-picker/transport");
        ui->addChild(node,14);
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
    bool previewing() const {return m_preview;}
    bool previewPlayer(PlayerObject* player) const {
        return m_preview && layer() && player && (player==layer()->m_player1 || player==layer()->m_player2);
    }
    void constrainPreview(PlayerObject* player) {
        if (!previewPlayer(player)) return;
        if (m_previewY) player->setPositionY(*m_previewY);
        player->m_yVelocity=0;
        player->m_isOutOfBounds=false;
        hidePreviewPlayers();
    }
    bool togglePreview() {
        auto editor=layer();
        if (!editor || !editor->m_objectLayer) return false;
        if (m_preview) {
            m_ui->onPlaytest(nullptr);
            hidePreviewPlayers();
            return true;
        }
        if (testing() || !captureCameraTransform()) return false;
        auto node=editor->m_objectLayer;
        m_previewState=PreviewState{{node->getPosition(),node->getScaleX(),node->getScaleY(),node->getRotationX(),node->getRotationY()},
            editor->m_previewMode,editor->m_previewShaders,editor->m_previewParticles,editor->m_previewAnimations};
        resetMusic(true);
        m_preview=true;m_previewY.reset();m_previewTail=0.f;
        m_previewEnd=225.f;
        struct StartFlags {
            std::vector<LevelSettingsObject*> items;
            ~StartFlags(){for(auto settings:items) settings->m_disableStartPos=false;}
        } starts;
        for (unsigned i=0;editor->m_objects && i<editor->m_objects->count();++i) {
            auto obj=static_cast<GameObject*>(editor->m_objects->objectAtIndex(i));
            if (!obj) continue;
            if (obj->m_objectID==31) {
                if (auto marker=typeinfo_cast<StartPosObject*>(obj);marker && marker->m_startSettings && !marker->m_startSettings->m_disableStartPos) {
                    starts.items.push_back(marker->m_startSettings);
                    marker->m_startSettings->m_disableStartPos=true;
                }
                continue;
            }
            auto x=obj->getPositionX();
            if (std::isfinite(x)) m_previewEnd=std::max(m_previewEnd,x+180.f);
        }
        editor->m_previewMode=true;editor->m_previewShaders=true;editor->m_previewParticles=true;editor->m_previewAnimations=true;
        m_ui->onPlaytest(nullptr);
        if (!testing() || !editor->m_player1) {beforeStop();afterStop();return false;}
        m_previewY=editor->m_player1->getPositionY();
        if (editor->m_isPlatformer) editor->m_player1->pushButton(PlayerButton::Right);
        m_previewLine=CCDrawNode::create();
        if (m_previewLine) {m_previewLine->setID("akiomae.color-picker/preview-playhead");addChild(m_previewLine);}
        m_locked=true;bindWheel();paintCamera();hidePreviewPlayers();
        return true;
    }
    void stepPreview(float dt) {
        if (!m_preview) return;
        auto editor=layer();
        if (!testing() || !editor || !editor->m_player1) {beforeStop();afterStop();return;}
        hidePreviewPlayers();
        auto player=editor->m_player1;
        if (m_previewLine) {
            m_previewLine->clear();
            auto size=CCDirector::sharedDirector()->getWinSize();
            auto pos=convertToNodeSpace(editor->m_objectLayer->convertToWorldSpace(player->getPosition()));
            if (pos.x>=0 && pos.x<=size.width) {
                auto y=size.height*.26f;
                m_previewLine->drawSegment({pos.x,y},{pos.x,size.height-18},1.25f,ccc4f(1.f,.67f,.29f,.9f));
                m_previewLine->drawDot({pos.x,size.height-18},3.f,ccc4f(1.f,.78f,.49f,1.f));
            }
        }
        if (editor->m_playbackMode==PlaybackMode::Playing && player->getPositionX()>=m_previewEnd) {
            m_previewTail+=std::clamp(dt,0.f,.10f);
            if (m_previewTail>1.5f) stopPreview();
        } else if (player->getPositionX()<m_previewEnd) m_previewTail=0.f;
    }
    void stopPreview() {if (m_preview && testing()) m_ui->onStopPlaytest(nullptr);}
    void beforeStop() {
        if (m_preview) {
            auto editor=layer();
            if (editor && editor->m_player1 && editor->m_isPlatformer) editor->m_player1->releaseButton(PlayerButton::Right);
            if (m_previewLine) m_previewLine->removeFromParent();
            m_previewLine=nullptr;
            if (editor && m_previewState) {
                editor->m_previewMode=m_previewState->mode;editor->m_previewShaders=m_previewState->shaders;
                editor->m_previewParticles=m_previewState->particles;editor->m_previewAnimations=m_previewState->animations;
            }
            m_preview=false;m_previewY.reset();
        }
        unlock();
    }
    void afterStop() {
        if (!m_previewState) return;
        if (auto editor=layer();editor && editor->m_objectLayer) {
            auto node=editor->m_objectLayer;
            auto view=m_previewState->view;
            node->setPosition(view.position);node->setScaleX(view.sx);node->setScaleY(view.sy);
            node->setRotationX(view.rx);node->setRotationY(view.ry);
            editor->updateVisibility(0.f);
        }
        m_previewState.reset();
    }
    template<class Update>
    void visibilityFromCamera(Update update) {
        auto editor=layer();
        if (!m_locked || !editor || !editor->m_objectLayer || !testing()) {update();return;}
        paintCamera();
        auto& state=editor->m_gameState;
#if GEODE_COMP_GD_VERSION == 22081
        auto& last=state.m_cameraPosition2;
#else
        auto& last=state.m_cameraLastPosition;
#endif
        struct Restore {
            LevelEditorLayer* editor;
            CCPoint& last;
            bool started,shake;
            float zoom,angle;
            CCPoint camera,savedLast;
            ~Restore() {
                auto& s=editor->m_gameState;
                editor->m_started=started;
                s.m_cameraShakeEnabled=shake;s.m_cameraZoom=zoom;s.m_cameraAngle=angle;
                s.m_cameraPosition=camera;last=savedLast;
            }
        } restore{editor,last,editor->m_started,state.m_cameraShakeEnabled,state.m_cameraZoom,state.m_cameraAngle,state.m_cameraPosition,last};
        auto origin=editor->m_objectLayer->convertToNodeSpace({0,0});
        if (!std::isfinite(origin.x) || !std::isfinite(origin.y)) {update();return;}
        // The visibility pass uses the object-layer viewport in editor mode before playback starts.
        // Switch only for that pass; camera triggers and the simulation retain their own state.
        editor->m_started=false;
        state.m_cameraShakeEnabled=false;state.m_cameraZoom=m_zoom;state.m_cameraAngle=0.f;
        state.m_cameraPosition=origin;last=origin;
        update();
    }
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
        if (m_preview) return true;
        if (m_locked) {unlock();refreshPausedView();return false;}
        if (!testing() || !captureCameraTransform()) return false;
        m_locked=true;bindWheel();paintCamera();refreshPausedView();
        return true;
    }
    void pointer(float delta) {
        if (!testing()) { if (m_locked) unlock(); return; }
        if (!m_locked || !layer()->m_objectLayer || !foreground()) {m_dragging=false;return;}
        auto before=m_position;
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
        if (before.x!=m_position.x || before.y!=m_position.y) {paintCamera();refreshPausedView();}
    }
    bool wheel(float y) {
        if (!std::isfinite(y) || y==0.f) return false;
        auto steps=std::clamp(std::abs(y)/120.f,1.f,4.f);
        return zoomAt(std::copysign(steps,-y),geode::cocos::getMousePos());
    }
    bool zoomCenter(bool closer) {
        auto size=CCDirector::sharedDirector()->getWinSize();
        return zoomAt(closer?1.f:-1.f,{size.width*.5f,size.height*.5f});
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
        m_preview=false;m_previewState.reset();m_previewLine=nullptr;
        unbindWheel();
        resetMusic(true);
        CCNode::onExit();
    }
};
}
