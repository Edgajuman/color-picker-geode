#pragma once

#include "RectOptimizer.hpp"
#include <Geode/Geode.hpp>
#include <windows.h>
#include <map>

namespace picker::editor {
using namespace geode::prelude;

class SpriteShapes {
    using Key=std::array<int,10>;
    std::map<Key,opt::Silhouette> m_cache;
    std::size_t m_read=0;
    struct Gl {
        using Names=void(APIENTRY*)(GLsizei,GLuint*);
        using Drop=void(APIENTRY*)(GLsizei,GLuint const*);
        using Bind=void(APIENTRY*)(GLenum,GLuint);
        using Attach=void(APIENTRY*)(GLenum,GLenum,GLenum,GLuint,GLint);
        using Check=GLenum(APIENTRY*)(GLenum);
        Names make=nullptr;
        Drop drop=nullptr;
        Bind bind=nullptr,buffer=nullptr;
        Attach attach=nullptr;
        Check check=nullptr;
    };
    template<class T> static T extension(char const* name) {
        auto proc=wglGetProcAddress(name);
        auto value=reinterpret_cast<std::intptr_t>(proc);
        return value==-1 || value<4?nullptr:reinterpret_cast<T>(proc);
    }
    static Gl gl() {
        return {extension<Gl::Names>("glGenFramebuffers"),extension<Gl::Drop>("glDeleteFramebuffers"),
            extension<Gl::Bind>("glBindFramebuffer"),extension<Gl::Bind>("glBindBuffer"),
            extension<Gl::Attach>("glFramebufferTexture2D"),extension<Gl::Check>("glCheckFramebufferStatus")};
    }
    static bool read(Key const& k,std::vector<GLubyte>& out) {
        if (!wglGetCurrentContext()) return false;
        auto api=gl();
        if (!api.make || !api.drop || !api.bind || !api.attach || !api.check) return false;
        constexpr GLenum readBinding=0x8CAA,readFramebuffer=0x8CA8,color=0x8CE0,complete=0x8CD5;
        constexpr GLenum packBinding=0x88ED,packBuffer=0x88EB;
        GLint previous=0;
        glGetIntegerv(readBinding,&previous);
        GLuint fbo=0;
        api.make(1,&fbo);
        if (!fbo) return false;
        api.bind(readFramebuffer,fbo);
        api.attach(readFramebuffer,color,GL_TEXTURE_2D,static_cast<GLuint>(k[0]),0);
        bool ok=api.check(readFramebuffer)==complete;
        if (ok) {
            GLint buffer=0;
            if (api.buffer) {
                glGetIntegerv(packBinding,&buffer);
                if (buffer) api.buffer(packBuffer,0);
            }
            constexpr std::array<GLenum,4> options {GL_PACK_ALIGNMENT,GL_PACK_ROW_LENGTH,GL_PACK_SKIP_ROWS,GL_PACK_SKIP_PIXELS};
            GLint saved[options.size()] {};
            for (unsigned i=0;i<options.size();++i) {
                glGetIntegerv(options[i],&saved[i]);
                glPixelStorei(options[i],i?0:1);
            }
            glReadBuffer(color);
            glReadPixels(k[1],k[2],k[3],k[4],GL_RGBA,GL_UNSIGNED_BYTE,out.data());
            for (unsigned i=0;i<options.size();++i) glPixelStorei(options[i],saved[i]);
            if (buffer) api.buffer(packBuffer,static_cast<GLuint>(buffer));
        }
        api.bind(readFramebuffer,static_cast<GLuint>(previous));
        api.drop(1,&fbo);
        return ok;
    }
    static opt::Silhouette analyze(Key const& k,std::vector<GLubyte> const& data) {
        opt::Silhouette out;
        int w=k[3],h=k[4],ow=k[5],oh=k[6];
        bool rotated=k[7]!=0;
        int tw=rotated?h:w,th=rotated?w:h;
        double left=(ow-tw)*.5+k[8],bottom=(oh-th)*.5+k[9];
        auto alpha=[&](double x,double y) {
            auto tx=static_cast<int>(std::floor(x*ow-left)),ty=static_cast<int>(std::floor(y*oh-bottom));
            if (tx<0 || tx>=tw || ty<0 || ty>=th) return 0;
            auto col=rotated?ty:tx;
            auto row=rotated?tx:th-1-ty;
            return static_cast<int>(data[(static_cast<std::size_t>(row)*w+col)*4+3]);
        };
        bool colored=false,coversFrame=tw==ow && th==oh && !k[8] && !k[9],simple=true,binary=true;
        int r=-1,g=-1,b=-1;
        for (std::size_t i=0;i<data.size();i+=4) {
            int opacity=data[i+3];
            bool opaque=opacity>=254;
            if (!opaque) coversFrame=false;
            if (opacity>1 && !opaque) binary=false;
            if (opaque) {
                if (!colored) { r=data[i]; g=data[i+1]; b=data[i+2]; colored=true; }
                if (std::abs(int(data[i])-r)>1 || std::abs(int(data[i+1])-g)>1 || std::abs(int(data[i+2])-b)>1) simple=false;
            }
        }
        out.binary=colored && binary;
        out.simpleInk=colored && simple;
        out.rectangular=coversFrame && out.simpleInk;
        auto texel=[&](int x,int y) {
            int col=rotated?y:x,row=rotated?x:th-1-y;
            return &data[(static_cast<std::size_t>(row)*w+col)*4];
        };
        auto same=[](auto a,auto b) {
            if (a[3]<=1 && b[3]<=1) return true;
            for (int i=0;i<4;++i) if (std::abs(int(a[i])-b[i])>1) return false;
            return true;
        };
        out.stretchX=tw==ow && !k[8] && colored;
        out.stretchY=th==oh && !k[9] && colored;
        for (int y=0;y<th && (out.stretchX || out.stretchY);++y) {
            for (int x=0;x<tw && (out.stretchX || out.stretchY);++x) {
                auto p=texel(x,y);
                if (out.stretchX && !same(p,texel(0,y))) out.stretchX=false;
                if (out.stretchY && !same(p,texel(x,0))) out.stretchY=false;
            }
        }
        constexpr auto n=opt::Silhouette::resolution;
        double hole=2.,outer=0.;
        for (unsigned j=0;j<n;++j) for (unsigned i=0;i<n;++i) {
            auto u=(i+.5)/n,v=(j+.5)/n;
            auto radius=std::hypot(2*u-1,2*v-1);
            const int a=alpha(u,v);
            if (a>=128) out.rows[j]|=1u<<i;
            if (a<254) hole=std::min(hole,radius);
            if (a>1) outer=std::max(outer,radius);
        }
        if (out.simpleInk && !out.rectangular && hole>.66 && outer>.6 && outer<1.12) {
            out.diskCore=hole-.09;
            out.diskOuter=outer+.09;
        }
        return out;
    }
public:
    opt::Silhouette const* inspect(CCSprite* sprite) {
        auto frame=sprite && sprite->getTexture()?sprite->displayFrame():nullptr;
        if (!frame) return nullptr;
        auto rect=frame->getRectInPixels();
        auto original=frame->getOriginalSizeInPixels();
        auto offset=frame->getOffsetInPixels();
        auto texture=sprite->getTexture();
        auto q=[](float x){return std::isfinite(x) && std::abs(x)<32768.f?static_cast<int>(std::lround(x)):0;};
        bool rotated=frame->isRotated();
        Key key{static_cast<int>(texture->getName()),q(rect.origin.x),q(rect.origin.y),
            q(rotated?rect.size.height:rect.size.width),q(rotated?rect.size.width:rect.size.height),
            q(original.width),q(original.height),rotated?1:0,q(offset.x),q(offset.y)};
        if (auto it=m_cache.find(key);it!=m_cache.end()) return &it->second;
        auto [x,y,w,h]=std::array{key[1],key[2],key[3],key[4]};
        if (!key[0] || x<0 || y<0 || w<1 || h<1 || key[5]<1 || key[6]<1 || w>640 || h>640 ||
            static_cast<unsigned>(x+w)>texture->getPixelsWide() || static_cast<unsigned>(y+h)>texture->getPixelsHigh() ||
            m_cache.size()>=96 || m_read+static_cast<std::size_t>(w)*h>1800000) return nullptr;
        m_read+=static_cast<std::size_t>(w)*h;
        std::vector<GLubyte> pixels(static_cast<std::size_t>(w)*h*4);
        if (!read(key,pixels)) return nullptr;
        auto [it,inserted]=m_cache.try_emplace(key,analyze(key,pixels));
        return &it->second;
    }
};
}
