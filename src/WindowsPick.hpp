#pragma once

#include "ColorMath.hpp"
#include "PickerLens.hpp"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <atomic>
#include <chrono>
#include <optional>
#include <thread>

namespace picker::win {
using Clock=std::chrono::steady_clock;
enum class State { Idle, Selecting, Selected, Cancelled, Unavailable };
struct Result { State state=State::Idle; RGB color {}; };

inline HWND topWindow(HWND hwnd) { return hwnd ? GetAncestor(hwnd,GA_ROOT) : nullptr; }
inline bool ownedByGame(HWND hwnd) {
    DWORD pid=0;
    return hwnd && GetWindowThreadProcessId(hwnd,&pid) && pid==GetCurrentProcessId();
}
inline HWND gameWindow() {
    if (auto dc=wglGetCurrentDC()) {
        if (auto hwnd=topWindow(WindowFromDC(dc)); ownedByGame(hwnd)) return hwnd;
    }
    auto hwnd=topWindow(GetActiveWindow());
    return ownedByGame(hwnd)?hwnd:nullptr;
}
inline std::optional<RGB> screenPixel(POINT point) {
    auto dc=GetDC(nullptr);
    if (!dc) return {};
    auto pixel=GetPixel(dc,point.x,point.y);
    ReleaseDC(nullptr,dc);
    if (pixel==CLR_INVALID) return {};
    return RGB{GetRValue(pixel),GetGValue(pixel),GetBValue(pixel)};
}

class Cursor {
    HCURSOR m_handle=nullptr;
    static float line(float x,float y,float ax,float ay,float bx,float by) {
        auto dx=bx-ax,dy=by-ay;
        auto t=std::clamp(((x-ax)*dx+(y-ay)*dy)/(dx*dx+dy*dy),0.f,1.f);
        auto px=x-ax-t*dx,py=y-ay-t*dy;
        return std::sqrt(px*px+py*py);
    }
public:
    explicit Cursor(RGB color) {
        BITMAPINFO info {};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=32;
        info.bmiHeader.biHeight=-32;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        void* data=nullptr;
        auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&data,nullptr,0);
        std::array<unsigned char,128> maskBits {};
        auto mask=CreateBitmap(32,32,1,1,maskBits.data());
        if (bitmap && mask && data) {
            auto pixels=static_cast<uint32_t*>(data);
            for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
                auto stem=line(float(x),float(y),4,27,19,12);
                auto bulb=line(float(x),float(y),17,14,25,6);
                auto collar=line(float(x),float(y),14,11,21,18);
                uint32_t ink=0;
                if (stem<2.6f || bulb<4.4f || collar<2.4f) ink=0xff111121u;
                if (stem<1.35f) ink=0xfffaf5ffu;
                if (bulb<3.15f || collar<1.15f) ink=0xff000000u|color.packed();
                if ((x==4 && y==27) || (x==3 && y==28)) ink=0xfffaf5ffu;
                pixels[y*32+x]=ink;
            }
            ICONINFO icon {};
            icon.xHotspot=4; icon.yHotspot=27; icon.hbmMask=mask; icon.hbmColor=bitmap;
            m_handle=static_cast<HCURSOR>(CreateIconIndirect(&icon));
        }
        if (bitmap) DeleteObject(bitmap);
        if (mask) DeleteObject(mask);
    }
    Cursor(Cursor const&)=delete;
    Cursor& operator=(Cursor const&)=delete;
    ~Cursor() { if (m_handle) DestroyCursor(m_handle); }
    HCURSOR get() const { return m_handle?m_handle:LoadCursor(nullptr,IDC_CROSS); }
};

class GamePick {
    HWND m_window=nullptr;
    Cursor m_cursor {{183,144,255}};
    PickerLens m_lens;
    bool m_showLens=false;
    Result m_result;
    bool m_pressed=false,m_cursorShown=false;
    std::optional<POINT> m_point;
    Clock::time_point m_started {},m_clicked {};
    static constexpr UINT_PTR subId=0xA710C010;
    static LRESULT CALLBACK input(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) {
        auto& pick=*reinterpret_cast<GamePick*>(ref);
        switch(message) {
            case WM_NCDESTROY:
                RemoveWindowSubclass(hwnd,input,id);
                pick.m_window=nullptr;
                pick.m_result.state=State::Cancelled;
                break;
            case WM_SETCURSOR:
                if (LOWORD(l)==HTCLIENT && pick.m_result.state==State::Selecting) { SetCursor(pick.m_cursor.get()); return TRUE; }
                break;
            case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
                pick.m_pressed=true;
                return 0;
            case WM_LBUTTONUP:
                if (pick.m_pressed && !pick.m_point && pick.m_result.state==State::Selecting) {
                    pick.m_point=POINT{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
                    pick.m_clicked=Clock::now();
                }
                pick.m_pressed=false;
                return 0;
            case WM_RBUTTONUP:
                pick.m_result.state=State::Cancelled;
                return 0;
            case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
            case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
                return 0;
            case WM_KEYDOWN:
                if (w==VK_ESCAPE) { pick.m_result.state=State::Cancelled; return 0; }
                break;
            case WM_KILLFOCUS: case WM_CANCELMODE:
                if (!pick.m_point) pick.m_result.state=State::Cancelled;
                break;
        }
        return DefSubclassProc(hwnd,message,w,l);
    }
    void finish(std::optional<RGB> color) {
        m_lens.hide();
        m_result=color ? Result{State::Selected,*color} : Result{State::Unavailable,{}};
        m_point.reset();
    }
public:
    bool begin(HWND window,bool showLens) {
        reset();
        if (!window || GetWindowThreadProcessId(window,nullptr)!=GetCurrentThreadId()) return false;
        if (!SetWindowSubclass(window,input,subId,reinterpret_cast<DWORD_PTR>(this))) return false;
        m_window=window; m_started=Clock::now(); m_result.state=State::Selecting;
        m_showLens=showLens;
        CURSORINFO cursor {};
        cursor.cbSize=sizeof(CURSORINFO);
        if (GetCursorInfo(&cursor) && !(cursor.flags&CURSOR_SHOWING)) { ShowCursor(TRUE); m_cursorShown=true; }
        SetCursor(m_cursor.get());
        return true;
    }
    template<class Sampler>
    void frame(HWND window,Sampler sample) {
        if (!m_point || !m_window || window!=m_window || m_result.state!=State::Selecting) return;
        RECT area {};
        if (!GetClientRect(window,&area) || m_point->x<0 || m_point->y<0 || m_point->x>=area.right || m_point->y>=area.bottom) {
            finish({});
            return;
        }
        if (auto pixel=sample(static_cast<int>(m_point->x),static_cast<int>(area.bottom-1-m_point->y))) finish(pixel);
    }
    Result poll() {
        if (m_result.state!=State::Selecting) return m_result;
        const auto now=Clock::now();
        if (m_point && now-m_clicked>std::chrono::milliseconds(350)) {
            auto point=*m_point;
            finish(ClientToScreen(m_window,&point) && topWindow(WindowFromPoint(point))==m_window ? screenPixel(point):std::nullopt);
        } else if (now-m_started>std::chrono::seconds(45)) m_result.state=State::Cancelled;
        if (m_showLens && !m_point && m_result.state==State::Selecting) {
            RECT rect{};
            POINT point{},a{},b{};
            if (GetForegroundWindow()==m_window && GetCursorPos(&point) && GetClientRect(m_window,&rect)) {
                b={rect.right,rect.bottom};
                if (ClientToScreen(m_window,&a) && ClientToScreen(m_window,&b)) {
                    rect={a.x,a.y,b.x,b.y};m_lens.update(point,&rect);
                } else m_lens.hide();
            } else m_lens.hide();
        }
        return m_result;
    }
    void reset() {
        if (m_window) {
            RemoveWindowSubclass(m_window,input,subId);
            if (GetForegroundWindow()==m_window) SetCursor(LoadCursor(nullptr,IDC_ARROW));
        }
        if (m_cursorShown) ShowCursor(FALSE);
        m_window=nullptr; m_pressed=false; m_cursorShown=false;
        m_lens.reset();
        m_point.reset(); m_result={};
    }
    bool pending() const { return m_point.has_value() && m_result.state==State::Selecting; }
};

class DesktopPick {
    static constexpr wchar_t maskClass[]=L"Akiomae.ColorPicker.Mask";
    static constexpr wchar_t hintClass[]=L"Akiomae.ColorPicker.Hint";
    struct Overlay {
        HWND game=nullptr,mask=nullptr,hint=nullptr,target=nullptr;
        Cursor cursor {{141,239,215}};
        PickerLens lens;
        bool showLens=false;
        bool armed=false,done=false;
        Clock::time_point started=Clock::now();
        Result outcome {State::Cancelled,{}};
        wchar_t const* text=L"";
        DesktopPick* picker=nullptr;

        void changeHint(wchar_t const* value,POINT point) {
            text=value;
            MONITORINFO info {};
            info.cbSize=sizeof(info);
            if (GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&info)) {
                const auto width=std::min(460L,info.rcWork.right-info.rcWork.left-16);
                auto x=info.rcWork.left+(info.rcWork.right-info.rcWork.left-width)/2;
                SetWindowPos(hint,HWND_TOPMOST,x,info.rcWork.top+24,width,54,SWP_NOACTIVATE|SWP_SHOWWINDOW);
            }
            InvalidateRect(hint,nullptr,FALSE);
        }
        void hide() { lens.hide(); ShowWindow(hint,SW_HIDE); ShowWindow(mask,SW_HIDE); }
        void show() {
            ShowWindow(mask,SW_SHOW);
            SetForegroundWindow(mask);
            SetCursor(cursor.get());
        }
        void close(Result result) {
            if (done) return;
            done=true; outcome=result;
            hide();
            PostQuitMessage(0);
        }
        void select(POINT point) {
            hide();
            DwmFlush();
            auto clicked=topWindow(WindowFromPoint(point));
            if (!armed) {
                if (!clicked || clicked==game || !IsWindowVisible(clicked) || IsIconic(clicked)) {
                    show(); changeHint(L"1 / 2  |  Selecciona una ventana visible o pulsa Espacio.",point);
                    return;
                }
                armed=true; target=clicked;
                show(); changeHint(L"2 / 2  |  Haz clic en el color de esa ventana.  Esc: cancelar.",point);
                return;
            }
            if (target && (!IsWindow(target) || IsIconic(target))) {
                armed=false; target=nullptr;
                show(); changeHint(L"1 / 2  |  La ventana ya no esta visible. Elige otra.",point);
                return;
            }
            if (target && clicked!=target) {
                show(); changeHint(L"2 / 2  |  Elige un punto visible de la ventana seleccionada.",point);
                return;
            }
            auto color=screenPixel(point);
            close(color?Result{State::Selected,*color}:Result{State::Unavailable,{}});
        }
        static LRESULT CALLBACK proc(HWND hwnd,UINT message,WPARAM w,LPARAM l) {
            if (message==WM_NCCREATE) SetWindowLongPtrW(hwnd,GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
            auto own=reinterpret_cast<Overlay*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
            if (!own) return DefWindowProcW(hwnd,message,w,l);
            switch (message) {
                case WM_SETCURSOR: SetCursor(own->cursor.get()); return TRUE;
                case WM_LBUTTONDOWN: return 0;
                case WM_LBUTTONUP: {
                    POINT point {GET_X_LPARAM(l),GET_Y_LPARAM(l)};
                    if (ClientToScreen(hwnd,&point)) own->select(point);
                    return 0;
                }
                case WM_RBUTTONUP: case WM_CLOSE:
                    own->close({State::Cancelled,{}}); return 0;
                case WM_KEYDOWN:
                    if (w==VK_ESCAPE) { own->close({State::Cancelled,{}}); return 0; }
                    if (w==VK_SPACE || w==VK_BACK) {
                        POINT point {}; GetCursorPos(&point);
                        own->target=nullptr; own->armed=w==VK_SPACE;
                        own->changeHint(own->armed?L"2 / 2  |  Elige un color del escritorio.  Esc: cancelar."
                            :L"1 / 2  |  Elige una ventana.  Espacio: escritorio.",point);
                        return 0;
                    }
                    break;
                case WM_TIMER:
                    if (own->picker->m_cancel || Clock::now()-own->started>std::chrono::seconds(60))
                        own->close({State::Cancelled,{}});
                    else if (own->armed && own->showLens) {
                        POINT point{};RECT area{};
                        if (GetCursorPos(&point)) {
                            if (!own->target) own->lens.update(point);
                            else if (!IsIconic(own->target) && GetWindowRect(own->target,&area)) own->lens.update(point,&area);
                            else own->lens.hide();
                        }
                    } else own->lens.hide();
                    return 0;
            }
            return DefWindowProcW(hwnd,message,w,l);
        }
        static LRESULT CALLBACK hintProc(HWND hwnd,UINT message,WPARAM w,LPARAM l) {
            if (message==WM_NCCREATE) SetWindowLongPtrW(hwnd,GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
            if (message==WM_NCHITTEST) return HTTRANSPARENT;
            if (message==WM_ERASEBKGND) return 1;
            if (message==WM_PAINT) {
                auto own=reinterpret_cast<Overlay*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
                PAINTSTRUCT paint {};
                auto dc=BeginPaint(hwnd,&paint);
                RECT area {}; GetClientRect(hwnd,&area);
                auto fill=CreateSolidBrush(RGB(27,24,46));
                auto stroke=CreateSolidBrush(RGB(141,239,215));
                FillRect(dc,&area,fill); FrameRect(dc,&area,stroke);
                DeleteObject(fill); DeleteObject(stroke);
                SetBkMode(dc,TRANSPARENT); SetTextColor(dc,RGB(247,244,255));
                auto prior=SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
                if (own) DrawTextW(dc,own->text,-1,&area,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_END_ELLIPSIS);
                if (prior) SelectObject(dc,prior);
                EndPaint(hwnd,&paint);
                return 0;
            }
            return DefWindowProcW(hwnd,message,w,l);
        }
    };
    std::atomic<State> m_state {State::Idle};
    std::atomic<bool> m_cancel {false};
    std::atomic<HWND> m_mask {nullptr};
    std::thread m_worker;
    RGB m_color {};

    Result run(HWND game,bool showLens) {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        Overlay overlay;
        overlay.game=game; overlay.picker=this; overlay.showLens=showLens;
        auto module=GetModuleHandleW(nullptr);
        auto newClass=[&](wchar_t const* name,WNDPROC proc) {
            WNDCLASSW cls {};
            cls.lpfnWndProc=proc; cls.hInstance=module; cls.lpszClassName=name;
            cls.hbrBackground=static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
            return RegisterClassW(&cls)!=0;
        };
        if (!newClass(maskClass,Overlay::proc)) return {State::Unavailable,{}};
        if (!newClass(hintClass,Overlay::hintProc)) { UnregisterClassW(maskClass,module); return {State::Unavailable,{}}; }
        auto x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
        auto width=GetSystemMetrics(SM_CXVIRTUALSCREEN),height=GetSystemMetrics(SM_CYVIRTUALSCREEN);
        overlay.mask=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_LAYERED,maskClass,L"Color Picker",WS_POPUP,
            x,y,width,height,nullptr,nullptr,module,&overlay);
        overlay.hint=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT,
            hintClass,L"",WS_POPUP,0,0,420,54,nullptr,nullptr,module,&overlay);
        const bool usable=overlay.mask && overlay.hint && SetLayeredWindowAttributes(overlay.mask,0,1,LWA_ALPHA) &&
            SetTimer(overlay.mask,1,showLens?42:120,nullptr);
        bool restore=false;
        if (usable && !m_cancel) {
            m_mask=overlay.mask;
            overlay.show();
            restore=ownedByGame(game) && !IsIconic(game) && ShowWindowAsync(game,SW_MINIMIZE);
            POINT point {}; GetCursorPos(&point);
            overlay.changeHint(L"1 / 2  |  Elige una ventana.  Espacio: escritorio.  Esc: cancelar.",point);
            MSG event {};
            while (!m_cancel && GetMessageW(&event,nullptr,0,0)>0) {
                TranslateMessage(&event);
                DispatchMessageW(&event);
            }
        } else if (!m_cancel) overlay.outcome.state=State::Unavailable;
        m_mask=nullptr;
        if (overlay.hint) DestroyWindow(overlay.hint);
        if (overlay.mask) DestroyWindow(overlay.mask);
        UnregisterClassW(hintClass,module);
        UnregisterClassW(maskClass,module);
        if (restore && ownedByGame(game) && IsIconic(game)) {
            ShowWindowAsync(game,SW_RESTORE);
            SetForegroundWindow(game);
        }
        return overlay.outcome;
    }
public:
    bool begin(HWND game,bool showLens) {
        if (m_state==State::Selecting) return false;
        if (m_worker.joinable()) m_worker.join();
        m_cancel=false; m_state=State::Selecting;
        try {
            m_worker=std::thread([this,game,showLens] {
                auto result=run(game,showLens);
                m_color=result.color;
                m_state.store(result.state);
            });
        } catch (...) { m_state=State::Unavailable; return false; }
        return true;
    }
    Result poll() {
        auto state=m_state.load();
        if (state==State::Selecting) return {state,{}};
        if (m_worker.joinable()) m_worker.join();
        return {state,m_color};
    }
    void stop() {
        m_cancel=true;
        if (auto hwnd=m_mask.load()) PostMessageW(hwnd,WM_CLOSE,0,0);
        if (m_worker.joinable()) m_worker.join();
        m_state=State::Idle;
    }
};
}
