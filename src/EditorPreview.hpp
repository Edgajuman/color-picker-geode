#pragma once

#include "EditorColor.hpp"
#include "RectOptimizer.hpp"
#include <cmath>
#include <vector>

namespace picker::preview {
using namespace geode::prelude;

inline LevelEditorLayer* editorLayer() {
    auto layer=LevelEditorLayer::get();
    auto ui=EditorUI::get();
    return layer && ui && layer->m_editorUI==ui && layer->m_playbackMode!=PlaybackMode::Playing ? layer : nullptr;
}
inline ccColor3B tint(GameObject* object,GJEffectManager* effects,editor::Part part,ccColor3B fallback) {
    auto color=part==editor::Part::Base ? object->m_baseColor : object->m_detailColor;
    if (!color || !color->m_defaultColorID || !effects) return fallback;
    auto base=editor::native(editor::channelColor(effects,object,part,color->getColorMode()));
    return color->m_usesHSV ? GameToolbox::transformColor(base,color->m_hsv) : base;
}
inline void copyLocalTransform(CCNode* out,CCNode* from) {
    out->setAnchorPoint(from->getAnchorPoint());
    out->setPosition(from->getPosition());
    out->setScaleX(from->getScaleX());
    out->setScaleY(from->getScaleY());
    out->setRotationX(from->getRotationX());
    out->setRotationY(from->getRotationY());
    out->setSkewX(from->getSkewX());
    out->setSkewY(from->getSkewY());
}
inline CCSprite* cloneSprite(CCSprite* source) {
    if (!source || !source->getTexture()) return nullptr;
    auto frame=source->displayFrame();
    if (!frame) return nullptr;
    auto sprite=CCSprite::createWithSpriteFrame(frame);
    if (!sprite) return nullptr;
    copyLocalTransform(sprite,source);
    sprite->setFlipX(source->isFlipX());
    sprite->setFlipY(source->isFlipY());
    sprite->setColor(source->getColor());
    sprite->setOpacity(source->getOpacity());
    sprite->setBlendFunc(source->getBlendFunc());
    return sprite;
}
inline void cloneChildren(CCNode* target,CCNode* source,GameObject* root,ccColor3B main,ccColor3B detail,int depth,int& left) {
    auto children=source->getChildren();
    if (!children || !depth) return;
    for (unsigned i=0;i<children->count() && left>0;++i) {
        auto native=static_cast<CCNode*>(children->objectAtIndex(i));
        if (!native || !native->isVisible()) continue;
        auto original=typeinfo_cast<CCSprite*>(native);
        auto duplicate=cloneSprite(original);
        if (duplicate) {
            --left;
            if (original==root->m_colorSprite) duplicate->setColor(detail);
            if (original==root->m_glowSprite) duplicate->setColor(main);
            target->addChild(duplicate,native->getZOrder());
            cloneChildren(duplicate,original,root,main,detail,depth-1,left);
        } else if (native->getChildrenCount()) {
            --left;
            auto group=CCNode::create();
            group->setContentSize(native->getContentSize());
            copyLocalTransform(group,native);
            target->addChild(group,native->getZOrder());
            cloneChildren(group,native,root,main,detail,depth-1,left);
        }
    }
}
struct Item {
    GameObject* object=nullptr;
    std::optional<opt::Rect> overrideBounds;
};
inline CCNode* clone(Item const& item,GJEffectManager* effects) {
    auto object=item.object;
    if (!object) return nullptr;
    auto sprite=cloneSprite(object);
    if (!sprite) return nullptr;
    auto main=tint(object,effects,editor::Part::Base,object->isTrigger()?object->getColor():ccc3(255,255,255));
    auto detail=tint(object,effects,editor::Part::Detail,main);
    sprite->setColor(main);
    if (auto base=object->m_baseColor; effects && base && base->m_defaultColorID) {
        if (auto action=effects->getColorSprite(base->getColorMode())) {
            sprite->setOpacity(static_cast<GLubyte>(std::clamp(float(action->m_opacity),0.f,255.f)));
        }
    }
    int budget=18;
    cloneChildren(sprite,object,object,main,detail,3,budget);
    if (object->m_colorSprite && object->m_colorSprite->getParent()!=object && object->m_colorSprite->isVisible()) {
        if (auto accent=cloneSprite(object->m_colorSprite)) {
            accent->setPosition({sprite->getContentSize().width/2,sprite->getContentSize().height/2});
            accent->setRotation(0);
            accent->setScale(1);
            accent->setColor(detail);
            sprite->addChild(accent);
        }
    }
    if (object->m_glowSprite && object->m_glowSprite->getParent() &&
        object->m_glowSprite->getParent()!=object && object->m_glowSprite->isVisible()) {
        if (auto glow=cloneSprite(object->m_glowSprite)) {
            auto s=sprite->getContentSize();
            glow->setPosition({s.width/2,s.height/2});
            glow->setRotation(0);
            glow->setScale(1);
            glow->setColor(main);
            sprite->addChild(glow,-1);
        }
    }
    if (item.overrideBounds) {
        auto b=*item.overrideBounds;
        auto size=sprite->getContentSize();
        if (size.width>0 && size.height>0) {
            sprite->setPosition({float(opt::units(b.left+b.right)/2),float(opt::units(b.bottom+b.top)/2)});
            sprite->setScaleX(float(b.width()/size.width));
            sprite->setScaleY(float(b.height()/size.height));
        }
    }
    return sprite;
}
inline std::vector<Item> selected(LevelEditorLayer* editor,unsigned limit) {
    std::vector<Item> out;
    if (!editor || !editor->m_editorUI) return out;
    auto objects=editor->m_editorUI->getSelectedObjects();
    if (!objects) return out;
    auto size=std::min(limit,objects->count());
    out.reserve(size);
    for (unsigned i=0;i<size;++i) out.push_back({static_cast<GameObject*>(objects->objectAtIndex(i)),{}});
    return out;
}
inline auto renderOrder(Item const& item) {
    auto object=item.object;
    int layer=int(object->m_zLayer);
    return std::pair{layer==0?int(object->m_defaultZLayer):layer,object->m_zOrder?object->m_zOrder:object->m_defaultZOrder};
}

class Viewport final : public CCLayer {
    CCNode* m_content=nullptr;
    CCPoint m_center {0,0},m_pan {0,0},m_last {0,0};
    CCSize m_extent {1,1},m_size {1,1};
    float m_fit=1.f,m_zoom=1.f;
    bool m_hasArt=false;

    bool init(CCSize size) {
        if (!CCLayer::init()) return false;
        m_size=size;
        setContentSize(size);
        setTouchMode(kCCTouchesOneByOne);
        setTouchPriority(-525);
        setTouchEnabled(true);
        auto stencil=CCDrawNode::create();
        CCPoint points[] {{0,0},{size.width,0},{size.width,size.height},{0,size.height}};
        stencil->drawPolygon(points,4,ccc4f(1,1,1,1),0,ccc4f(0,0,0,0));
        auto scissor=CCClippingNode::create(stencil);
        scissor->setAlphaThreshold(.05f);
        addChild(scissor);
        auto grid=CCDrawNode::create();
        auto color=ccc4f(.67f,.58f,.81f,.125f);
        for (float x=9;x<size.width;x+=12) for (float y=9;y<size.height;y+=12) grid->drawDot({x,y},.49f,color);
        scissor->addChild(grid,-1);
        m_content=CCNode::create();
        scissor->addChild(m_content);
        return true;
    }
    void transform() {
        auto s=m_fit*m_zoom;
        auto maxX=std::max(m_size.width*.35f,m_extent.width*s/2);
        auto maxY=std::max(m_size.height*.35f,m_extent.height*s/2);
        m_pan.x=std::clamp(m_pan.x,-maxX,maxX);
        m_pan.y=std::clamp(m_pan.y,-maxY,maxY);
        m_content->setScale(s);
        m_content->setPosition({m_size.width/2-m_center.x*s+m_pan.x,m_size.height/2-m_center.y*s+m_pan.y});
    }
public:
    static Viewport* create(CCSize size) {
        auto viewport=new Viewport;
        if (!viewport->init(size)) { delete viewport; return nullptr; }
        viewport->autorelease();
        return viewport;
    }
    bool ccTouchBegan(CCTouch* touch,CCEvent*) override {
        if (!m_hasArt) return false;
        for (auto node=static_cast<CCNode*>(this);node;node=node->getParent()) if (!node->isVisible()) return false;
        m_last=convertToNodeSpace(touch->getLocation());
        return m_last.x>=0 && m_last.x<=m_size.width && m_last.y>=0 && m_last.y<=m_size.height;
    }
    void ccTouchMoved(CCTouch* touch,CCEvent*) override {
        auto next=convertToNodeSpace(touch->getLocation());
        m_pan.x+=next.x-m_last.x;
        m_pan.y+=next.y-m_last.y;
        m_last=next;
        transform();
    }
    void resetZoom() { m_zoom=1.f; m_pan=CCPoint{0,0}; transform(); }
    void zoom(float amount) {
        if (!m_hasArt) return;
        auto next=std::clamp(m_zoom*amount,.4f,6.f);
        m_pan.x*=next/m_zoom; m_pan.y*=next/m_zoom;
        m_zoom=next;
        transform();
    }
    unsigned level() const { return static_cast<unsigned>(std::lround(m_zoom*100)); }
    unsigned show(std::vector<Item> items,GJEffectManager* effects,bool fit=false) {
        m_content->removeAllChildren();
        std::erase_if(items,[](auto const& item){return !item.object;});
        std::stable_sort(items.begin(),items.end(),[](auto const& a,auto const& b){return renderOrder(a)<renderOrder(b);});
        float l=0,r=0,b=0,t=0;
        unsigned count=0;
        m_content->setPosition({0,0});
        m_content->setScale(1.f);
        for (auto const& item:items) {
            auto node=clone(item,effects);
            if (!node) continue;
            auto rect=node->boundingBox();
            if (!std::isfinite(rect.getMinX()) || !std::isfinite(rect.getMaxX()) ||
                !std::isfinite(rect.getMinY()) || !std::isfinite(rect.getMaxY())) continue;
            m_content->addChild(node,static_cast<int>(count));
            float minX=rect.getMinX(), maxX=rect.getMaxX(), minY=rect.getMinY(), maxY=rect.getMaxY();
            l=count==0?minX:std::min(l,minX); r=count==0?maxX:std::max(r,maxX);
            b=count==0?minY:std::min(b,minY); t=count==0?maxY:std::max(t,maxY);
            ++count;
        }
        m_hasArt=count>0;
        m_extent=CCSize{std::max(1.f,r-l),std::max(1.f,t-b)};
        m_center=CCPoint{(l+r)/2,(b+t)/2};
        m_fit=std::min({(m_size.width-22)/m_extent.width,(m_size.height-22)/m_extent.height,5.f});
        if (fit) resetZoom(); else transform();
        return count;
    }
};
}
