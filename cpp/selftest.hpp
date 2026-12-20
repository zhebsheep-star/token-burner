#pragma once
#include "controls.hpp"

// Self-tests never load saved settings or send credentials.
inline bool snapshot(App& a,int w,int h,const wchar_t* path) {
    a.resize(w,h,1);
    Bitmap bitmap(w,h,PixelFormat32bppPARGB);
    { Graphics g(&bitmap); a.paint(g); }
    CLSID png{};
    return GetEncoderClsid(L"image/png",png) && bitmap.Save(path,&png,nullptr)==Ok;
}

inline int renderTest() {
    App a;
    if (!snapshot(a,1180,800,L"empty-test.png")) return 1;
    a.form.field[InputPrice]=L"0.25";
    a.form.field[OutputPrice]=L"1.00";
    a.form.field[Interval]=L"0.1";
    a.startJob();
    for (int i=0;i<500 && a.running;++i) { Sleep(25); a.pump(); }
    if (a.failed || a.running || a.rows.size()!=12 || !a.input || !a.output) return 2;
    a.until=0;
    if (!snapshot(a,1440,920,L"render.png")) return 3;
    a.action(Advanced); a.action(Cumulative); a.action(Logs);
    if (!snapshot(a,1280,720,L"advanced-test.png")) return 4;
    FILE* f=_wfopen(L"render.txt",L"w");
    if (!f) return 5;
    fprintf(f,"rounds=%zu total=%lld input=%lld output=%lld cost=%.6f\n",a.rows.size(),
            a.input+a.output,a.input,a.output,a.cost);
    fclose(f);
    return 0;
}
inline int smokeTest() {
    App a;
    a.form.field[Rounds]=L"0";
    a.form.field[Interval]=L"0.2";
    a.action(StartRun);
    auto waitFor=[&](size_t count) {
        for (int i=0;i<150 && a.rows.size()<count;++i) { Sleep(20); a.pump(); }
        return a.rows.size()>=count;
    };
    if (!waitFor(1)) return 1;
    a.action(PauseRun);
    Sleep(500); a.pump();
    auto paused=a.rows.size();
    Sleep(550); a.pump();
    if (paused!=a.rows.size()) return 2;
    a.action(PauseRun);
    if (!waitFor(paused+1)) return 3;
    a.action(StartRun);
    for (int i=0;i<50 && a.running;++i) { Sleep(10); a.pump(); }
    FILE* f=_wfopen(L"smoke.txt",L"w");
    if (!f) return 4;
    fprintf(f,"paused=%zu resumed=%zu total=%lld running=%d\n",paused,a.rows.size(),a.input+a.output,a.running);
    fclose(f);
    return a.running || a.failed ? 5 : 0;
}
inline int networkTest() {
    Control ctl;
    Settings cfg;
    cfg.base=L"http://127.0.0.1:18080/v1";
    cfg.model=L"mock-alpha";
    auto u=api::models(cfg,ctl);
    if (u.kind!=Kind::Models || u.models.size()!=16) return 1;
    ChatLog chat{{true,"测试 \"json\" \n中文"}};
    for (auto wire : {Chat,Anthropic,Responses,Auto}) {
        cfg.wire=wire;
        cfg.model=wire==Auto?L"only-responses":L"mock-alpha";
        Reply r=api::call(cfg,chat,256,ctl);
        if (!r.error.empty() || r.output!=128 || r.input<1 || r.estimated || r.text.empty()) return 2+wire;
        if (wire==Auto && cfg.wire!=Responses) return 6;
    }
    cfg.model=L"broken-stream";
    if (api::call(cfg,chat,256,ctl).error.empty()) return 7;
    cfg.model=L"slow";
    double t=now();
    std::thread cancel([&]{ Sleep(250); ctl.stop=true; });
    auto result=api::call(cfg,chat,256,ctl);
    cancel.join();
    if (result.error.empty() || now()-t>2) return 8;
    return 0;
}

inline int controlsTest(App& a) {
    // Exercise the native edit controls and hit regions on a hidden window.
    a.resize(1280,800,1);
    auto click=[&](int id) {
        Bitmap b(1280,800,PixelFormat32bppPARGB);
        Graphics g(&b);
        a.paint(g);
        for (auto h : a.hits) if (h.id==id) {
            auto& r=h.area;
            auto coords=MAKELPARAM((int)((r.X+r.Width/2)*a.scale),(int)((r.Y+r.Height/2)*a.scale));
            SendMessageW(a.hwnd,WM_LBUTTONDOWN,0,coords);
            return true;
        }
        return false;
    };
    if (!click(Edit+Provider) || !click(Item+1) || a.form.field[Base]!=presets[1].base) return 1;
    if (!click(Edit+Key) || !a.edit || !SendMessageW(a.edit,EM_GETPASSWORDCHAR,0,0)) return 2;
    SetWindowTextW(a.edit,L"dummy");
    SendMessageW(a.edit,WM_KEYDOWN,VK_TAB,0);
    if (a.editing!=Model || a.form.field[Key]!=L"dummy") return 3;
    if (!click(Edit+Provider) || !click(Item) || !a.form.field[Key].empty()) return 4;
    if (!click(Edit+Rounds) || !a.edit) return 5;
    SetWindowTextW(a.edit,L"4");
    SendMessageW(a.edit,WM_KEYDOWN,VK_ESCAPE,0);
    if (a.form.field[Rounds]!=L"12") return 6;
    if (!click(Edit+Strategy) || !click(Item+Pyramid) || a.form.mode!=Pyramid) return 7;
    if (!click(Advanced) || !click(Edit+Protocol) || !click(Item+Responses) || a.form.wire!=Responses) return 8;
    if (!click(Fetch)) return 9;
    for (int i=0;i<50 && a.fetching;++i) { Sleep(10); a.pump(); }
    if (a.menu!=Fetch || !click(Item+1) || a.form.field[Model]!=L"offline-sim-fast") return 10;
    return 0;
}

