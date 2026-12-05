#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>

namespace picker::win {
class PickerLens {
    static constexpr wchar_t name[]=L"Akiomae.EditorTools.PickerLens";
    static constexpr int pixels=11, radius=pixels/2, cell=11, edge=7, top=7;
    static constexpr int side=pixels*cell, width=side+edge*2, height=top+side+26;
    using Time=std::chrono::steady_clock;
    HWND m_window=nullptr;
    HDC m_dc=nullptr;
    HBITMAP m_sample=nullptr;
    HGDIOBJ m_previous=nullptr;
    std::uint32_t* m_bits=nullptr;
    BITMAPINFO m_info{};
    RECT m_windowRect{};
    POINT m_last{};
    Time::time_point m_read{};
    bool m_shown=false;

    static void fill(HDC dc,RECT const& r,COLORREF ink) {
        auto brush=CreateSolidBrush(ink);
        if (brush) {FillRect(dc,&r,brush);DeleteObject(brush);}
    }
    static void frame(HDC dc,RECT const& r,COLORREF ink) {
        auto brush=CreateSolidBrush(ink);
        if (brush) {FrameRect(dc,&r,brush);DeleteObject(brush);}
    }
    static void code(HDC dc,std::uint32_t color) {
        static constexpr unsigned char glyphs[][7]={
            {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},
            {2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},
            {14,17,17,14,17,17,14},{14,17,17,15,1,1,14},{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},
            {15,16,16,16,16,16,15},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
            {10,10,31,10,31,10,10}
        };
        SetDCBrushColor(dc,RGB(253,249,255));
        auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        int y=top+side+6;
        for (int i=0;i<7;++i) {
            auto digit=i?(color>>((6-i)*4))&15u:16u;
            int x=edge+24+i*12;
            for (int row=0;row<7;++row) for (int bit=0;bit<5;++bit) if (glyphs[digit][row]&(16>>bit)) {
                RECT px{x+bit*2,y+row*2,x+bit*2+2,y+row*2+2};
                FillRect(dc,&px,brush);
            }
        }
    }
    void paint(HDC dc) const {
        fill(dc,{0,0,width,height},RGB(20,17,31));
        frame(dc,{0,0,width,height},RGB(146,119,195));
        if (!m_bits) return;
        SetStretchBltMode(dc,COLORONCOLOR);
        StretchDIBits(dc,edge,top,side,side,0,0,pixels,pixels,m_bits,&m_info,DIB_RGB_COLORS,SRCCOPY);
        SetDCBrushColor(dc,RGB(42,35,55));
        auto grid=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        for (int i=1;i<pixels;++i) {
            RECT v{edge+i*cell,top,edge+i*cell+1,top+side};
            RECT h{edge,top+i*cell,edge+side,top+i*cell+1};
            FillRect(dc,&v,grid);FillRect(dc,&h,grid);
        }
        int x=edge+radius*cell,y=top+radius*cell;
        frame(dc,{x-1,y-1,x+cell+1,y+cell+1},RGB(0,0,0));
        frame(dc,{x,y,x+cell,y+cell},RGB(255,255,255));
        auto center=m_bits[radius*pixels+radius]&0xffffffu;
        fill(dc,{edge,top+side+5,edge+15,height-5},RGB((center>>16)&255,(center>>8)&255,center&255));
        frame(dc,{edge,top+side+5,edge+15,height-5},RGB(146,119,195));
        code(dc,center);
    }
    static LRESULT CALLBACK input(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
        if (message==WM_NCCREATE) SetWindowLongPtrW(hwnd,GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        if (message==WM_NCHITTEST) return HTTRANSPARENT;
        if (message==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (message==WM_ERASEBKGND) return 1;
        if (message==WM_PAINT) {
            PAINTSTRUCT state{};
            auto dc=BeginPaint(hwnd,&state);
            if (auto own=reinterpret_cast<PickerLens*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA))) own->paint(dc);
            EndPaint(hwnd,&state);
            return 0;
        }
        return DefWindowProcW(hwnd,message,wp,lp);
    }
    bool open() {
        if (m_window) return m_bits!=nullptr;
        static bool const registered=[] {
            WNDCLASSW wc{};
            wc.lpfnWndProc=input;
            wc.hInstance=GetModuleHandleW(nullptr);
            wc.lpszClassName=name;
            return RegisterClassW(&wc)!=0;
        }();
        if (!registered) return false;
        m_window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_LAYERED,
            name,L"",WS_POPUP,0,0,width,height,nullptr,nullptr,GetModuleHandleW(nullptr),this);
        if (!m_window) return false;
        SetLayeredWindowAttributes(m_window,0,255,LWA_ALPHA);
        m_info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        m_info.bmiHeader.biWidth=pixels;m_info.bmiHeader.biHeight=-pixels;
        m_info.bmiHeader.biPlanes=1;m_info.bmiHeader.biBitCount=32;m_info.bmiHeader.biCompression=BI_RGB;
        m_dc=CreateCompatibleDC(nullptr);
        void* data=nullptr;
        if (m_dc) m_sample=CreateDIBSection(m_dc,&m_info,DIB_RGB_COLORS,&data,nullptr,0);
        if (m_sample && data) {
            m_previous=SelectObject(m_dc,m_sample);
            m_bits=static_cast<std::uint32_t*>(data);
        }
        return m_bits!=nullptr;
    }
public:
    PickerLens()=default;
    PickerLens(PickerLens const&)=delete;
    PickerLens& operator=(PickerLens const&)=delete;
    ~PickerLens() { reset(); }
    void hide() {
        if (m_shown) ShowWindow(m_window,SW_HIDE);
        m_shown=false;
    }
    void reset() {
        hide();
        if (m_window) DestroyWindow(m_window);
        if (m_previous) SelectObject(m_dc,m_previous);
        if (m_sample) DeleteObject(m_sample);
        if (m_dc) DeleteDC(m_dc);
        m_window=nullptr;m_dc=nullptr;m_previous=nullptr;m_sample=nullptr;m_bits=nullptr;
    }
    void update(POINT point,RECT const* limit=nullptr) {
        if (limit && !PtInRect(limit,point)) {hide();return;}
        auto now=Time::now();
        if (m_shown && point.x==m_last.x && point.y==m_last.y && now-m_read<std::chrono::milliseconds(150)) return;
        if (!open()) return;
        MONITORINFO monitor{};
        monitor.cbSize=sizeof(monitor);
        if (!GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&monitor)) return;
        RECT patch{point.x-radius,point.y-radius,point.x+radius+1,point.y+radius+1};
        RECT source{},cut{};
        if (!IntersectRect(&source,&patch,&monitor.rcMonitor)) {hide();return;}
        if (limit) {if (!IntersectRect(&cut,&source,limit)) {hide();return;}source=cut;}
        if (m_shown && IntersectRect(&cut,&source,&m_windowRect)) {hide();DwmFlush();}
        auto dc=GetDC(nullptr);
        if (!dc) {hide();return;}
        PatBlt(m_dc,0,0,pixels,pixels,BLACKNESS);
        bool ok=BitBlt(m_dc,source.left-patch.left,source.top-patch.top,source.right-source.left,source.bottom-source.top,
            dc,source.left,source.top,SRCCOPY);
        ReleaseDC(nullptr,dc);
        if (!ok) {hide();return;}
        GdiFlush();
        auto r=monitor.rcWork;
        long x=point.x+20,y=point.y+20;
        if (x+width>r.right) x=point.x-width-20;
        if (y+height>r.bottom) y=point.y-height-20;
        x=std::clamp(x,r.left,std::max(r.left,r.right-width));
        y=std::clamp(y,r.top,std::max(r.top,r.bottom-height));
        SetWindowPos(m_window,HWND_TOPMOST,x,y,width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        m_shown=true;m_windowRect={x,y,x+width,y+height};m_last=point;m_read=now;
        InvalidateRect(m_window,nullptr,FALSE);
    }
};
}
