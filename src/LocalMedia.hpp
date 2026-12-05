#pragma once

#include <Geode/Geode.hpp>
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <tuple>

namespace picker::props {
using namespace geode::prelude;
using Bytes=std::vector<unsigned char>;
inline constexpr std::size_t byteLimit=5u*1024*1024;
inline constexpr unsigned dimensionLimit=2048,frameLimit=180;
inline bool gifHeader(Bytes const& bytes) {
    if (bytes.size()<14) return false;
    auto id=std::string_view(reinterpret_cast<char const*>(bytes.data()),6);
    return id=="GIF87a" || id=="GIF89a";
}
inline std::pair<unsigned,unsigned> gifDimensions(Bytes const& bytes) {
    return {unsigned(bytes[6])+256u*bytes[7],unsigned(bytes[8])+256u*bytes[9]};
}
inline bool dimensionsOK(unsigned w,unsigned h) {return w && h && w<=dimensionLimit && h<=dimensionLimit;}
struct Media {
    struct Frame {Ref<CCTexture2D> texture;unsigned endMs=0;};
    std::vector<Frame> frames;
    bool animated() const {return frames.size()>1;}
    CCTexture2D* at(double ms=0.) const {
        if (frames.empty()) return nullptr;
        if (!animated()) return frames.front().texture.data();
        auto seek=static_cast<unsigned>(std::fmod(std::max(0.,ms),double(frames.back().endMs)));
        auto frame=std::upper_bound(frames.begin(),frames.end(),seek,[](unsigned t,auto const& f){return t<f.endMs;});
        return frame!=frames.end()?frame->texture.data():frames.front().texture.data();
    }
};
namespace media {
template<class T>
struct Com {
    T* value=nullptr;
    Com()=default;
    Com(Com const&)=delete;
    Com& operator=(Com const&)=delete;
    ~Com(){if (value) value->Release();}
    T** put(){return &value;}
    T* operator->() const {return value;}
};
struct Apartment {
    HRESULT status=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    ~Apartment(){if (SUCCEEDED(status)) CoUninitialize();}
};
inline unsigned query(IWICMetadataQueryReader* reader,wchar_t const* name,unsigned fallback=0) {
    if (!reader) return fallback;
    PROPVARIANT val{};
    auto result=fallback;
    if (SUCCEEDED(reader->GetMetadataByName(name,&val))) {
        if (val.vt==VT_UI1) result=val.bVal;
        else if (val.vt==VT_UI2) result=val.uiVal;
        else if (val.vt==VT_UI4) result=val.ulVal;
        else if (val.vt==VT_BOOL) result=val.boolVal!=VARIANT_FALSE;
    }
    PropVariantClear(&val);
    return result;
}
inline Ref<CCTexture2D> upload(Bytes const& rgba,unsigned w,unsigned h) {
    auto texture=new CCTexture2D;
    if (!texture->initWithData(rgba.data(),kCCTexture2DPixelFormat_RGBA8888,w,h,{float(w),float(h)})) {
        texture->release();return {};
    }
    Ref<CCTexture2D> keep(texture);
    texture->release();
    return keep;
}
struct Tile {unsigned x=0,y=0,w=0,h=0,delay=100,disposal=0;bool transparent=false;};
inline bool readPixels(IWICImagingFactory* factory,IWICBitmapFrameDecode* frame,Tile tile,Bytes& pixels) {
    unsigned w=0,h=0;
    if (FAILED(frame->GetSize(&w,&h))) return false;
    Com<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(frame,GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return false;
    Com<IWICBitmapScaler> scaled;
    IWICBitmapSource* source=converter.value;
    if (w!=tile.w || h!=tile.h) {
        if (FAILED(factory->CreateBitmapScaler(scaled.put())) ||
            FAILED(scaled->Initialize(source,tile.w,tile.h,WICBitmapInterpolationModeNearestNeighbor))) return false;
        source=scaled.value;
    }
    pixels.resize(std::size_t(tile.w)*tile.h*4);
    return SUCCEEDED(source->CopyPixels(nullptr,tile.w*4,static_cast<unsigned>(pixels.size()),pixels.data()));
}
inline void fill(Bytes& canvas,unsigned width,Tile tile,std::array<unsigned char,4> color) {
    for (unsigned row=0;row<tile.h;++row) {
        auto out=canvas.data()+(std::size_t(tile.y+row)*width+tile.x)*4;
        for (unsigned x=0;x<tile.w;++x,out+=4) std::copy_n(color.data(),4,out);
    }
}
inline void combine(Bytes& canvas,unsigned width,Tile tile,Bytes const& rgba) {
    for (unsigned y=0;y<tile.h;++y) {
        auto out=canvas.data()+(std::size_t(tile.y+y)*width+tile.x)*4;
        auto in=rgba.data()+std::size_t(y)*tile.w*4;
        for (unsigned x=0;x<tile.w;++x,in+=4,out+=4) {
            if (in[3]==0) continue;
            if (in[3]==255 || out[3]==0) {std::copy_n(in,4,out);continue;}
            unsigned a=in[3],b=unsigned(out[3])*(255-a)/255;
            for (int c=0;c<3;++c) out[c]=static_cast<unsigned char>((in[c]*a+out[c]*b)/(a+b));
            out[3]=static_cast<unsigned char>(a+b);
        }
    }
}
inline std::shared_ptr<Media> decode(Bytes& bytes) {
    if (bytes.empty()) return {};
    Apartment apartment;
    if (FAILED(apartment.status) && apartment.status!=RPC_E_CHANGED_MODE) return {};
    Com<IWICImagingFactory> factory;
    auto factoryId=__uuidof(IWICImagingFactory);
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,factoryId,reinterpret_cast<void**>(factory.put())))) return {};
    Com<IWICStream> stream;
    Com<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateStream(stream.put())) || FAILED(stream->InitializeFromMemory(bytes.data(),static_cast<DWORD>(bytes.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.value,nullptr,WICDecodeMetadataCacheOnDemand,decoder.put()))) return {};
    const auto gif=gifHeader(bytes);
    unsigned count=1,width=0,height=0;
    if (gif) {
        std::tie(width,height)=gifDimensions(bytes);
        if (FAILED(decoder->GetFrameCount(&count)) || count==0 || count>frameLimit) return {};
    } else {
        Com<IWICBitmapFrameDecode> first;
        if (FAILED(decoder->GetFrame(0,first.put())) || FAILED(first->GetSize(&width,&height))) return {};
    }
    if (!dimensionsOK(width,height)) return {};
    std::vector<Tile> tiles(count);
    bool transparent=!gif;
    for (unsigned i=0;i<count;++i) {
        auto& tile=tiles[i];
        Com<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(i,frame.put())) || FAILED(frame->GetSize(&tile.w,&tile.h))) return {};
        if (gif) {
            Com<IWICMetadataQueryReader> reader;
            if (SUCCEEDED(frame->GetMetadataQueryReader(reader.put()))) {
                tile.x=query(reader.value,L"/imgdesc/Left");tile.y=query(reader.value,L"/imgdesc/Top");
                tile.delay=std::clamp(query(reader.value,L"/grctlext/Delay",10)*10u,20u,10000u);
                tile.disposal=query(reader.value,L"/grctlext/Disposal");
                tile.transparent=query(reader.value,L"/grctlext/TransparencyFlag")!=0;transparent|=tile.transparent;
            }
        }
        if (!tile.w || !tile.h || tile.x>=width || tile.y>=height || tile.w>width-tile.x || tile.h>height-tile.y) return {};
    }
    constexpr double pixelsBudget=8.*1024*1024/4;
    auto edge=gif?768.:1024.;
    auto ratio=std::min({1.,edge/std::max(width,height),std::sqrt(pixelsBudget/(double(count)*width*height))});
    auto w=std::max(1u,static_cast<unsigned>(std::floor(width*ratio)));
    auto h=std::max(1u,static_cast<unsigned>(std::floor(height*ratio)));
    std::array<unsigned char,4> background{};
    if (gif && !transparent) {
        Com<IWICMetadataQueryReader> reader;
        Com<IWICPalette> palette;
        std::array<WICColor,256> colors{};
        unsigned used=0;
        if (SUCCEEDED(decoder->GetMetadataQueryReader(reader.put())) && SUCCEEDED(factory->CreatePalette(palette.put())) &&
            SUCCEEDED(decoder->CopyPalette(palette.value)) && SUCCEEDED(palette->GetColors(256,colors.data(),&used))) {
            auto index=query(reader.value,L"/logscrdesc/BackgroundColorIndex",256);
            if (index<used) {
                auto c=colors[index];
                background={static_cast<unsigned char>(c>>16),static_cast<unsigned char>(c>>8),static_cast<unsigned char>(c),255};
            }
        }
    }
    Bytes canvas(std::size_t(w)*h*4),previous,patch;
    fill(canvas,w,{0,0,w,h},background);
    auto result=std::make_shared<Media>();
    result->frames.reserve(count);
    unsigned elapsed=0;
    for (unsigned i=0;i<count;++i) {
        auto tile=tiles[i];
        auto x=std::min(w-1,tile.x*w/width),y=std::min(h-1,tile.y*h/height);
        auto right=std::max(x+1,(tile.x+tile.w)*w/width),bottom=std::max(y+1,(tile.y+tile.h)*h/height);
        tile.x=x;tile.y=y;tile.w=right-x;tile.h=bottom-y;
        Com<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(i,frame.put())) || !readPixels(factory.value,frame.value,tile,patch)) return {};
        if (tile.disposal==3) previous=canvas;
        combine(canvas,w,tile,patch);
        auto texture=upload(canvas,w,h);
        if (!texture.data()) return {};
        elapsed+=tile.delay;
        result->frames.push_back({std::move(texture),elapsed});
        if (tile.disposal==2) fill(canvas,w,tile,background);
        else if (tile.disposal==3) canvas.swap(previous);
    }
    return result;
}
}
}
