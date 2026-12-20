#include "controls.hpp"
#include "selftest.hpp"

static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        app->hwnd = hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,(LONG_PTR)app);
    }
    if (!app) return DefWindowProcW(hwnd,msg,wp,lp);
    App& a=*app;
    switch (msg) {
        case WM_CREATE:
            if (!a.testing) a.form.load();
            a.brush=CreateSolidBrush(RGB(16,18,23));
            SetTimer(hwnd,1,160,nullptr);
            return 0;
        case WM_GETMINMAXINFO: {
            auto info=reinterpret_cast<MINMAXINFO*>(lp);
            info->ptMinTrackSize={960,660};
            return 0;
        }
        case WM_DPICHANGED: {
            RECT r=*reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
            return 0;
        }
        case WM_SIZE:
            if (wp!=SIZE_MINIMIZED && LOWORD(lp)>0 && HIWORD(lp)>0) {
                a.finishEdit(); a.menu=-1;
                a.resize(LOWORD(lp),HIWORD(lp),GetDpiForWindow(hwnd)/96.f);
                a.repaint();
            }
            return 0;
        case WM_ERASEBKGND: return 1;
        case WM_CTLCOLOREDIT:
            SetTextColor((HDC)wp,RGB(244,245,247));
            SetBkColor((HDC)wp,RGB(16,18,23));
            return (LRESULT)a.brush;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc=BeginPaint(hwnd,&ps);
            RECT r;
            GetClientRect(hwnd,&r);
            if (r.right && r.bottom) {
                Bitmap frame(r.right,r.bottom,PixelFormat32bppPARGB);
                { Graphics g(&frame); a.paint(g); }
                Graphics target(dc);
                target.DrawImage(&frame,0,0);
            }
            EndPaint(hwnd,&ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            PointF p(GET_X_LPARAM(lp)/a.scale,GET_Y_LPARAM(lp)/a.scale);
            int id=a.hit(p);
            if (id!=a.hover || a.plot.Contains(p) || a.plot.Contains(a.mouse)) a.repaint();
            a.hover=id; a.mouse=p;
            TRACKMOUSEEVENT e{sizeof(e),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&e);
            break;
        }
        case WM_MOUSELEAVE: a.mouse={-1,-1}; a.hover=-1; a.repaint(); return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp)==HTCLIENT && a.hover>=0) {
                SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: {
            auto id=a.hit({GET_X_LPARAM(lp)/a.scale,GET_Y_LPARAM(lp)/a.scale});
            if (msg==WM_LBUTTONDOWN) a.action(id);
            else if (id>Edit && id<Edit+FieldCount && id!=Edit+Strategy && id!=Edit+Protocol) {
                a.action(id);
                if (a.edit) SendMessageW(a.edit,WM_CONTEXTMENU,(WPARAM)a.edit,GetMessagePos());
            }
            return 0;
        }
        case WM_MOUSEWHEEL: a.scrollBy(GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1); return 0;
        case WM_KEYDOWN:
            if (wp==VK_ESCAPE) { a.menu=-1; a.repaint(); }
            else if (a.menu>=0) {
                if (wp==VK_RETURN) a.action(Item+a.selected);
                else if (wp==VK_UP || wp==VK_DOWN) {
                    a.selected=std::clamp(a.selected+(wp==VK_UP?-1:1),0,(int)a.choices.size()-1);
                    a.scroll=std::clamp(a.scroll,std::max(0,a.selected-6),a.selected);
                    a.repaint();
                }
            } else if (wp==VK_TAB) a.advanceEdit(GetKeyState(VK_SHIFT)<0);
            else if (!(lp&(1<<30))) {
                if (wp==VK_SPACE) a.toggle();
                if (wp==VK_F5) a.action(StartRun);
                if (wp=='S' && GetKeyState(VK_CONTROL)<0) a.action(SaveCSV);
            }
            return 0;
        case Changed: a.pump(); return 0;
        case WM_TIMER:
            if (a.running && !IsIconic(hwnd)) a.repaint();
            if (a.until && now()>=a.until) { a.until=0; a.repaint(); }
            return 0;
        case WM_CLOSE:
            a.finishEdit();
            a.control.stop=true;
            if (!a.testing && !a.form.save())
                MessageBoxW(hwnd,L"无法保存配置，请确认程序目录可写。",L"Token Burner",MB_ICONWARNING);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY: KillTimer(hwnd,1); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}

static int desktop(HINSTANCE instance,int cmd,bool testing) {
    App app;
    app.testing=testing;
    WNDCLASSW wc{};
    wc.hInstance=instance;
    wc.lpszClassName=L"TokenBurnerV3";
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(instance,L"MAINICON");
    wc.lpfnWndProc=windowProc;
    if (!RegisterClassW(&wc)) return 1;
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    float dpi=GetDpiForSystem()/96.f;
    int w=std::min((int)(1456*dpi),(int)(area.right-area.left-20));
    int h=std::min((int)(960*dpi),(int)(area.bottom-area.top-20));
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"Token Burner",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        (area.left+area.right-w)/2,(area.top+area.bottom-h)/2,w,h,nullptr,nullptr,instance,&app);
    if (!window) return 1;
    if (testing) {
        int rc=controlsTest(app);
        DestroyWindow(window);
        return rc;
    }
    BOOL dark=TRUE;
    DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
    ShowWindow(window,cmd);
    UpdateWindow(window);
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR args,int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ULONG_PTR token;
    GdiplusStartupInput startup;
    if (GdiplusStartup(&token,&startup,nullptr)!=Ok) return 1;
    wstring mode=Trim(args);
    int result=mode==L"--render-test"?renderTest():mode==L"--smoke"?smokeTest():
        mode==L"--test-models"?networkTest():mode==L"--ui-test"?desktop(instance,show,true):
        mode.empty()?desktop(instance,show,false):2;
    GdiplusShutdown(token);
    return result;
}
