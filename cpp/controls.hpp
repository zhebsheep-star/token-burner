#pragma once
#include "dashboard.hpp"
#include <commctrl.h>

void App::exportToDialog() {
    if (rows.empty()) return;
    wchar_t path[MAX_PATH] = L"TokenBurner.csv";
    OPENFILENAMEW d{};
    d.lStructSize=sizeof(d); d.hwndOwner=hwnd; d.lpstrFile=path; d.nMaxFile=MAX_PATH;
    d.lpstrFilter=L"CSV (*.csv)\0*.csv\0"; d.lpstrDefExt=L"csv";
    d.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&d)) return;
    auto f=_wfopen(path,L"wb");
    bool ok=false;
    if (f) {
        fprintf(f,"round,input_tokens,output_tokens,total_tokens,cumulative_tokens,seconds,elapsed_s,cost_usd,clipped,estimated\r\n");
        for (auto& r:rows)
            fprintf(f,"%lld,%lld,%lld,%lld,%lld,%.3f,%.3f,%.8f,%d,%d\r\n",
                r.n,r.input,r.output,r.input+r.output,r.total,r.seconds,r.elapsed,r.cost,r.clipped,r.estimated);
        ok=!ferror(f);
        ok=fclose(f)==0 && ok;
    }
    log(ok?L"已导出轮次明细":L"文件写入失败",ok?green:red,true);
}

static LRESULT CALLBACK editProc(HWND win,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR ref) {
    auto app=reinterpret_cast<App*>(ref);
    if (msg==WM_KEYDOWN) {
        if (wp==VK_RETURN || wp==VK_ESCAPE) { app->finishEdit(wp==VK_RETURN); return 0; }
        if (wp==VK_TAB) { app->advanceEdit(GetKeyState(VK_SHIFT)<0); return 0; }
        if ((wp=='A') && GetKeyState(VK_CONTROL)<0) { SendMessageW(win,EM_SETSEL,0,-1); return 0; }
    }
    if (msg==WM_PASTE && OpenClipboard(win)) {
        auto h=GetClipboardData(CF_UNICODETEXT);
        if (h) {
            auto data=static_cast<const wchar_t*>(GlobalLock(h));
            if (data) {
                wstring s(data);
                GlobalUnlock(h);
                s.erase(std::remove_if(s.begin(),s.end(),[](wchar_t ch){return ch<32;}),s.end());
                SendMessageW(win,EM_REPLACESEL,TRUE,(LPARAM)s.c_str());
            }
        }
        CloseClipboard();
        return 0;
    }
    return DefSubclassProc(win,msg,wp,lp);
}

void App::beginEdit(int id) {
    if (locked()) return;
    for (auto& h : hits) if (h.id==Edit+id) {
        RectF r=h.area;
        int fh=(int)std::round(14*scale);
        edit=CreateWindowExW(0,L"EDIT",form.field[id].c_str(),WS_CHILD|ES_AUTOHSCROLL|(id==Key?ES_PASSWORD:0),
            (int)((r.X+11)*scale),(int)((r.Y+r.Height/2-10)*scale),(int)((r.Width-22)*scale),
            (int)(22*scale),hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!edit) return;
        editing=id;
        if (font) DeleteObject(font);
        font=CreateFontW(-fh,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
        SetWindowSubclass(edit,editProc,1,(DWORD_PTR)this);
        SendMessageW(edit,WM_SETFONT,(WPARAM)font,TRUE);
        SendMessageW(edit,EM_SETLIMITTEXT,id==Prompt?7500:id==Base?2000:id==Key?4096:id==Model?512:18,0);
        ShowWindow(edit,SW_SHOW);
        SetFocus(edit);
        SendMessageW(edit,EM_SETSEL,0,-1);
        return;
    }
}

void App::finishEdit(bool save) {
    if (editing<0) return;
    wchar_t buf[8192]{};
    if (save) {
        GetWindowTextW(edit,buf,8192);
        if (editing==Base) {
            bool changed=form.field[Base]!=Trim(buf);
            form.setBase(buf);
            if (changed) {
                if (form.field[Base].empty()) form.field[Model]=presets[0].model;
                else if (form.field[Model].find(L"offline-sim")==0) form.field[Model].clear();
            }
        } else form.field[editing]=Trim(buf);
    }
    editing=-1;
    DestroyWindow(edit); edit=nullptr;
    SetFocus(hwnd);
    repaint();
}
void App::advanceEdit(bool back) {
    vector<int> order;
    for (auto& h:hits) if (h.id>=Edit && h.id<Edit+FieldCount && h.id!=Edit+Provider &&
        h.id!=Edit+Strategy && h.id!=Edit+Protocol) order.push_back(h.id-Edit);
    if (order.empty()) return;
    int count=(int)order.size();
    int next=std::find(order.begin(),order.end(),editing)-order.begin();
    next=next==count?(back?count-1:0):(next+count+(back?-1:1))%count;
    finishEdit();
    beginEdit(order[next]);
}

void App::openMenu(int id) {
    menu=id; selected=scroll=0;
    for (auto& h:hits) if (h.id==(id==Fetch?Edit+Model:id)) anchor=h.area;
    if (id==Fetch) {
        auto it=std::find(choices.begin(),choices.end(),form.field[Model]);
        if (it!=choices.end()) selected=(int)(it-choices.begin());
    } else {
        choices.clear();
        if (id==Edit+Provider) {
            for (auto& p:presets) {
                if (form.field[Base]==p.base) selected=(int)choices.size();
                choices.emplace_back(p.name);
            }
        } else if (id==Edit+Strategy) {
            for (int i=0;i<5;i++) choices.push_back(wstring(modes[i])+L"    /    "+names[i]);
            selected=form.mode;
        } else {
            for (auto name:wires) choices.emplace_back(name);
            selected=form.wire;
        }
    }
    scroll=std::max(0,selected-6);
}
void App::scrollBy(int delta) {
    if (menu>=0) scroll=std::clamp(scroll+delta,0,std::max(0,(int)choices.size()-7));
    else if (table.Contains(mouse)) page+=delta;
    hover=-1;
    repaint();
}
void App::action(int id) {
    finishEdit();
    until=0;
    if (menu>=0) {
        int index=id-Item;
        if (index>=0 && index<(int)choices.size()) {
            if (menu==Edit+Provider) {
                form.setBase(presets[index].base);
                form.field[Model]=presets[index].model;
                form.wire=Auto;
            } else if (menu==Fetch) form.field[Model]=choices[index];
            else if (menu==Edit+Strategy) form.mode=index;
            else form.wire=index;
        }
        menu=-1; hover=-1; repaint(); return;
    }
    switch (id) {
        case StartRun:
            if (locked()) control.stop=true;
            else startJob();
            break;
        case Advanced: advanced=!advanced; break;
        case PauseRun: toggle(); break;
        case Fetch:
            for (auto& h:hits) if (h.id==Edit+Model) anchor=h.area;
            startJob(true);
            break;
        case Reset: if (!locked()) clear(); break;
        case Cumulative: case PerRound: cumulative=id==Cumulative; break;
        case Records: case Logs: logs=id==Logs; page=0; break;
        case Older: ++page; break;
        case Newer: --page; break;
        case SaveCSV: exportToDialog(); break;
        case Edit+Provider: case Edit+Strategy: case Edit+Protocol:
            if (!locked()) openMenu(id);
            break;
        default: if (id>=Edit && id<Edit+FieldCount) beginEdit(id-Edit); break;
    }
    repaint();
}
