#pragma once
#include "config.hpp"
#include "api.hpp"
#include "draw.hpp"

enum Action { StartRun = 20, PauseRun, Advanced, Fetch, PerRound, Cumulative, Records, Logs, Older, Newer,
              SaveCSV, Reset, Edit = 100, Item = 1000 };
constexpr UINT Changed = WM_APP + 1;
struct Hit { int id; RectF area; };
struct Entry { wstring stamp, message; ARGB color; };

struct App {
    HWND hwnd = nullptr, edit = nullptr;
    HFONT font = nullptr;
    HBRUSH brush = nullptr;
    int editing = -1, hover = -1, menu = -1, scroll = 0, selected = 0;
    float width = 1440, height = 920, scale = 1, side = 326;
    PointF mouse{-1,-1};
    RectF plot{}, table{}, anchor{};
    vector<Hit> hits;
    vector<wstring> choices;
    bool advanced = false, cumulative = false, logs = false, testing = false;
    bool running = false, fetching = false, failed = false;
    int page = 0, pageSize = 4;
    Form form;
    Control control;
    Settings session;
    Count input = 0, output = 0;
    double cost = 0, start = 0, elapsed = 0, until = 0;
    wstring notice, state = L"就绪";
    ARGB noticeColor = theme::label;
    vector<Round> rows;
    vector<Entry> entries;
    std::thread worker;
    std::mutex mutex;
    std::deque<Update> updates;

    ~App() {
        control.stop = true;
        if (worker.joinable()) worker.join();
        if (font) DeleteObject(font);
        if (brush) DeleteObject(brush);
    }
    bool locked() const { return running || fetching; }
    void repaint() { if (hwnd) InvalidateRect(hwnd,nullptr,FALSE); }
    void resize(int w, int h, float dpi) {
        scale = std::min({w/1180.f,h/800.f,std::max(dpi,std::min(w/1440.f,h/920.f))});
        width = w/scale; height = h/scale;
        side = std::clamp(width*.235f,304.f,360.f);
    }
    void log(const wstring& msg, ARGB tone = theme::label, bool alert = false) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        entries.push_back({timerText(t.wHour*3600 + t.wMinute*60 + t.wSecond),msg,tone});
        if (alert) { notice = msg; noticeColor = tone; until = now() + 5; }
        repaint();
    }
    void post(Update u) {
        std::lock_guard<std::mutex> guard(mutex);
        updates.push_back(std::move(u));
        if (hwnd) PostMessageW(hwnd,Changed,0,0);
    }
    void pump() {
        std::deque<Update> local;
        { std::lock_guard<std::mutex> guard(mutex); local.swap(updates); }
        for (auto& u : local) {
            if (u.kind == Kind::Sample) {
                auto& s = u.sample;
                input += s.input; output += s.output; cost += s.cost;
                rows.push_back(s);
                log(L"第 " + Num(s.n) + L" 轮完成    ·    " + Num(s.input+s.output) + L" tokens" +
                    (s.clipped ? L"    ·    已裁剪上下文" : L"") + (s.estimated ? L"    ·    估算" : L""));
            } else if (u.kind == Kind::Retry) log(u.message,theme::amber,true);
            else {
                if (worker.joinable()) worker.join();
                if (running) {
                    elapsed = now() - start;
                    failed = u.kind == Kind::Error;
                    state = failed ? L"运行失败" : control.stop ? L"已停止" : L"已完成";
                }
                bool cancelled = fetching && control.stop;
                running = fetching = false;
                if (cancelled) log(L"已取消获取模型");
                else if (u.kind == Kind::Models) {
                    choices = std::move(u.models);
                    openMenu(Fetch);
                    log(L"已获取 " + Num(choices.size()) + L" 个模型");
                } else if (u.kind == Kind::Error) {
                    log(u.message,theme::red,true); logs = true; page = 0;
                } else log(u.message,theme::green,true);
            }
        }
        repaint();
    }
    void clear() {
        input = output = 0;
        cost = elapsed = until = 0;
        page = 0; failed = logs = false;
        rows.clear(); entries.clear(); state = L"就绪";
        session = Settings{};
    }
    void startJob(bool models = false) {
        if (locked()) return;
        Settings cfg;
        try { cfg = form.read(models); }
        catch (const wstring& msg) { log(msg,theme::red,true); return; }
        if (!models) {
            if (hwnd && !cfg.base.empty()) {
                auto msg = L"即将向 " + cfg.base + L" 发送请求，可能产生费用。\n\n模型  " + cfg.model +
                    L"\n最大轮数  " + (cfg.rounds ? Num(cfg.rounds) : L"不限") +
                    L"\nToken 预算  " + (cfg.budget ? Num(cfg.budget) : L"不限") +
                    L"\n\n用量按响应结算，最后一轮可能超出预算。确认开始？";
                if (MessageBoxW(hwnd,msg.c_str(),L"开始在线运行",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONINFORMATION) != IDOK)
                    return;
            }
            clear();
            session = cfg;
            session.key.clear();
            start = now();
            running = true;
            log(cfg.base.empty() ? L"离线模拟已开始" : L"在线运行已开始",theme::green);
        } else fetching = true;
        control.reset();
        worker = std::thread([this, cfg = std::move(cfg), models] {
            try {
                if (models) post(api::models(cfg,control));
                else runSession(cfg, control, api::call, [this](Update u) { post(std::move(u)); });
            } catch (const std::exception&) { post({Kind::Error,L"任务中断，请检查配置"}); }
        });
    }
    void toggle() {
        if (!running || control.stop) return;
        control.paused = !control.paused;
        log(control.paused ? L"已请求暂停，将等待本轮完成" : L"继续运行");
    }

    void exportToDialog();
    void beginEdit(int id);
    void finishEdit(bool save = true);
    void advanceEdit(bool back);
    void openMenu(int id);
    void action(int id);
    void scrollBy(int delta);
    int hit(PointF p) const {
        for (auto it = hits.rbegin(); it != hits.rend(); ++it)
            if (it->area.Contains(p)) return it->id;
        return -1;
    }
    void button(Canvas&,int,RectF,const wstring&,Icon,bool active=true,ARGB fill=theme::raised,ARGB fg=theme::ink);
    void header(Canvas&);
    void sidebar(Canvas&);
    void metrics(Canvas&,RectF);
    void trend(Canvas&,RectF);
    void composition(Canvas&,RectF);
    void history(Canvas&,RectF);
    void footer(Canvas&);
    void overlay(Canvas&);
    void paint(Graphics&);
};
