// ===========================================================================
//  ui_v2.inc — 新版界面布局（由 main.cpp 包含）
//  设计坐标系 1600x1000，按窗口等比缩放并居中。
// ===========================================================================
#ifndef UI_V2_INC
#define UI_V2_INC

// ---------------------------------------------------------------------------
// 小工具
// ---------------------------------------------------------------------------
static std::wstring ClockNow() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t b[16];
    swprintf(b, 16, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    return b;
}

static std::wstring CompactNum(double v) {
    wchar_t b[32];
    if (v >= 1e6) swprintf(b, 32, L"%.1fm", v / 1e6);
    else if (v >= 1e3) swprintf(b, 32, L"%.1fk", v / 1e3);
    else swprintf(b, 32, L"%.0f", v);
    return b;
}

static long long NiceCeil(long long v) {
    if (v <= 1) return 1;
    double e = std::floor(std::log10((double)v));
    double base = std::pow(10.0, e);
    double f = (double)v / base;
    double nf;
    if (f <= 1.0) nf = 1.0;
    else if (f <= 1.5) nf = 1.5;
    else if (f <= 2.0) nf = 2.0;
    else if (f <= 2.5) nf = 2.5;
    else if (f <= 3.0) nf = 3.0;
    else if (f <= 4.0) nf = 4.0;
    else if (f <= 5.0) nf = 5.0;
    else if (f <= 6.0) nf = 6.0;
    else if (f <= 8.0) nf = 8.0;
    else nf = 10.0;
    return (long long)(nf * base + 0.5);
}

static std::wstring AxisLabel(long long v) {
    if (v <= 0) return L"0";
    wchar_t b[32];
    if (v >= 1000000) {
        double m = v / 1e6;
        if (std::fabs(m - std::round(m)) < 0.05) swprintf(b, 32, L"%.0fm", std::round(m));
        else swprintf(b, 32, L"%.1fm", m);
        return b;
    }
    if (v >= 1000) {
        double kk = v / 1000.0;
        if (std::fabs(kk - std::round(kk)) < 0.05) swprintf(b, 32, L"%.0fk", std::round(kk));
        else swprintf(b, 32, L"%.1fk", kk);
        return b;
    }
    return std::to_wstring(v);
}

// 从 /models 响应里取出 data[].id
static void ExtractModelIds(const std::string& body, std::vector<std::wstring>& out) {
    out.clear();
    size_t pos = 0;
    if (!mini::FindValuePos(body, "data", pos)) return;
    while (pos < body.size() && body[pos] != '[') ++pos;
    if (pos >= body.size()) return;
    ++pos;
    while (pos < body.size()) {
        while (pos < body.size() && (body[pos] == ' ' || body[pos] == '\n' ||
                                     body[pos] == '\r' || body[pos] == '\t' || body[pos] == ',')) ++pos;
        if (pos >= body.size() || body[pos] == ']') break;
        if (body[pos] == '{') {
            size_t st = pos;
            int depth = 0;
            bool inStr = false;
            while (pos < body.size()) {
                char c = body[pos];
                if (inStr) {
                    if (c == '\\') ++pos;
                    else if (c == '"') inStr = false;
                } else {
                    if (c == '"') inStr = true;
                    else if (c == '{') ++depth;
                    else if (c == '}') { --depth; if (depth == 0) { ++pos; break; } }
                }
                ++pos;
            }
            std::string obj = body.substr(st, pos - st);
            size_t vp = 0;
            if (mini::FindValuePos(obj, "id", vp)) {
                size_t si = vp;
                mini::SkipWs(obj, si);
                std::string id;
                if (mini::ReadString(obj, si, id) && !id.empty()) out.push_back(ToW(id));
            }
        } else {
            ++pos;
        }
    }
}

// ---------------------------------------------------------------------------
// 坐标 / 文本 / 面板辅助
// ---------------------------------------------------------------------------
void App::Txt(Graphics& g, float x, float y, const std::wstring& s, Font* f, ARGB c, Align a, float w) {
    if (!f || s.empty()) return;
    float ww = DS(w);
    RectF r;
    if (a == AL_LEFT) r = RectF(DX(x), DY(y) - DS(12), ww, DS(24));
    else if (a == AL_CENTER) r = RectF(DX(x) - ww / 2.0f, DY(y) - DS(12), ww, DS(24));
    else r = RectF(DX(x) - ww, DY(y) - DS(12), ww, DS(24));
    Text(g, s, r, f, c, a);
}

void App::Panel(Graphics& g, float x0, float y0, float x1, float y1) {
    RectF r = DR(x0, y0, x1, y1);
    FillRound(g, r, DS(10), C_PANEL);
    StrokeRound(g, r, DS(10), C_LINE);
}

void App::HLine(Graphics& g, float x0, float x1, float y) {
    Pen pen(Color(C_LINE), std::max(1.0f, DS(1)));
    g.DrawLine(&pen, DX(x0), DY(y), DX(x1), DY(y));
}

// ---------------------------------------------------------------------------
// 布局与字体
// ---------------------------------------------------------------------------
void App::UpdateLayout() {
    if (W <= 0 || H <= 0) return;
    K = std::min((float)W / 1600.0f, (float)H / 1000.0f);
    if (K <= 0.01f) K = 0.01f;
    OX = ((float)W - 1600.0f * K) / 2.0f;
    OY = ((float)H - 1000.0f * K) / 2.0f;
    if (std::fabs(K - fontK) > 1e-4f) {
        fontK = K;
        RebuildFonts();
    }
}

void App::DeleteFonts() {
    delete fTitle; delete fSub; delete fLabel; delete fInput;
    delete fNumBig; delete fNum; delete fNumMid; delete fSmall;
    delete fMono; delete fMonoSm; delete fKpiLabel; delete fUib; delete fMonoB;
    fTitle = fSub = fLabel = fInput = fNumBig = fNum = fNumMid = fSmall = nullptr;
    fMono = fMonoSm = fKpiLabel = fUib = fMonoB = nullptr;
}

void App::RebuildFonts() {
    DeleteFonts();
    auto p = [&](float v) { return v * K; };
    fTitle = MakeFont(L"Segoe UI", p(19), FontStyleBold);
    fSub = MakeFont(L"Microsoft YaHei UI", p(11), FontStyleRegular);
    fLabel = MakeFont(L"Microsoft YaHei UI", p(11), FontStyleRegular);
    fInput = MakeFont(L"Microsoft YaHei UI", p(12), FontStyleRegular);
    fNumBig = MakeFont(L"Segoe UI", p(32), FontStyleBold);
    fNum = MakeFont(L"Segoe UI", p(24), FontStyleBold);
    fNumMid = MakeFont(L"Segoe UI", p(30), FontStyleBold);
    fSmall = MakeFont(L"Microsoft YaHei UI", p(10), FontStyleRegular);
    fMono = MakeFont(L"Consolas", p(12), FontStyleRegular);
    fMonoSm = MakeFont(L"Consolas", p(10), FontStyleRegular);
    fKpiLabel = MakeFont(L"Microsoft YaHei UI", p(11), FontStyleRegular);
    fUib = MakeFont(L"Microsoft YaHei UI", p(13), FontStyleBold);
    fMonoB = MakeFont(L"Consolas", p(12), FontStyleBold);
}

void App::AddLog(const std::wstring& msg, const std::wstring& val, int tone) {
    LogRow r;
    r.ts = ClockNow();
    r.msg = msg;
    r.val = val;
    r.tone = tone;
    logRows.push_back(std::move(r));
    while (logRows.size() > 200) logRows.pop_front();
}

// ---------------------------------------------------------------------------
// 顶栏
// ---------------------------------------------------------------------------
void App::DrawHeader(Graphics& g) {
    SolidBrush bg{Color(C_PANEL)};
    g.FillRectangle(&bg, RectF(0, 0, (REAL)W, DY(64)));
    HLine(g, 0, 1600, 64);

    // 标记
    FillRound(g, DR(24, 19, 50, 45), DS(7), C_ACCENT);
    {
        Pen pen(Color(0xFF180A05), std::max(1.0f, DS(2.2f)));
        pen.SetLineJoin(LineJoinRound);
        GraphicsPath path;
        path.AddLine(DX(30), DY(40), DX(35), DY(35));
        path.AddLine(DX(35), DY(35), DX(40), DY(37));
        path.AddLine(DX(40), DY(37), DX(45), DY(26));
        g.DrawPath(&pen, &path);
    }

    Txt(g, 64, 32, L"Token Burner", fTitle, C_TEXT, AL_LEFT, 300);
    Txt(g, 216, 32, L"纯 token 消耗器 · 单线程串行", fSub, C_FAINT, AL_LEFT, 320);

    bool run = running.load();
    bool pz = paused.load();

    ARGB stCol = run ? (pz ? C_WARN : C_GOOD) : (errorState ? C_BAD : C_FAINT);
    float tw = 0;
    {
        RectF bb;
        StringFormat sf;
        sf.SetFormatFlags(StringFormatFlagsNoWrap);
        g.MeasureString(status.c_str(), (INT)status.size(), fSub,
                        RectF(0, 0, DS(600), DS(30)), &sf, &bb);
        tw = bb.Width / K;  // 设计坐标宽度
    }
    float tx = 1338;
    float dotCx = tx - tw - 10;
    SolidBrush dotB{Color(stCol)};
    g.FillEllipse(&dotB, RectF(DX(dotCx - 4), DY(28), DS(8), DS(8)));
    Txt(g, tx, 32, status, fSub, stCol, AL_RIGHT, 600);

    // 暂停 / 继续 按钮
    {
        RectF br = DR(1352, 16, 1450, 48);
        hits[ID_BTN_PAUSE] = br;
        bool hov = run && InRect(br, mouse);
        FillRound(g, br, DS(6), hov ? 0xFF232833 : 0xFF1D212A);
        if (run) StrokeRound(g, br, DS(6), hov ? C_LINE2 : C_LINE);
        Txt(g, 1401, 32, pz ? L"继续" : L"暂停", fInput, run ? C_TEXT : C_FAINT, AL_CENTER, 200);
    }

    // 主按钮：空闲时开始，运行中停止
    {
        int mid = run ? ID_BTN_STOP : ID_BTN_START;
        RectF mr = DR(1462, 16, 1580, 48);
        hits[mid] = mr;
        bool hov = InRect(mr, mouse);
        FillRound(g, mr, DS(6), hov ? 0xFFFF7048 : C_ACCENT);
        Txt(g, 1521, 32, run ? L"停止" : L"开始", fUib, 0xFF180A20, AL_CENTER, 200);
    }
}

// ---------------------------------------------------------------------------
// 左侧：配置
// ---------------------------------------------------------------------------
void App::Field(Graphics& g, int id, const RectF& r) {
    hits[id] = r;
    int f = id - ID_FIELD_BASE;
    bool foc = focus == id;
    bool hov = InRect(r, mouse);
    bool arrow = (f == F_BASE);

    FillRound(g, r, DS(6), C_SUNKEN);
    StrokeRound(g, r, DS(6), foc ? C_ACCENT : (hov ? C_LINE2 : C_LINE),
                foc ? std::max(1.0f, DS(1.4f)) : std::max(1.0f, DS(1)));

    std::wstring val;
    ARGB col = C_TEXT;
    if (foc) {
        if (f == F_KEY) val = std::wstring(editBuf.size(), L'•');
        else val = editBuf;
    } else {
        val = fText[f];
        if (f == F_KEY) {
            if (val.empty()) { val = L"未填写"; col = C_FAINT; }
            else { val = L"已保存 · 点击修改"; col = C_MUTED; }
        } else if (f == F_BASE) {
            if (Trim(val).empty()) { val = L"离线模拟 · 不联网"; col = C_FAINT; }
        } else if (f == F_ROUNDS && Trim(val) == L"0") {
            val = L"不限";
        }
        if (val.empty()) col = C_FAINT;
    }

    RectF tr(r.X + DS(10), r.Y, r.Width - DS(10) - (arrow ? DS(24) : DS(10)), r.Height);
    Font* vf = fInput;
    if (f == F_MODEL) vf = fMono;
    Text(g, val, tr, vf, col, AL_LEFT);

    if (foc) {
        // 极简插入符：量出光标前文本的宽度
        std::wstring pre = editBuf.substr(0, caret);
        if (f == F_KEY) pre = std::wstring(pre.size(), L'•');
        RectF bbox;
        StringFormat sf;
        sf.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
        g.MeasureString(pre.c_str(), (INT)pre.size(), vf, RectF(0, 0, DS(4000), r.Height), &sf, &bbox);
        float x = tr.X + bbox.Width;
        if (caretOn) {
            SolidBrush cb{Color(C_ACCENT)};
            g.FillRectangle(&cb, RectF(x, r.Y + DS(8), std::max(1.0f, DS(1.6f)), r.Height - DS(16)));
        }
    }
}

void App::DrawConfig(Graphics& g) {
    Panel(g, 20, 84, 360, 940);

    // 内容较高时允许滚动，先钳制滚动量
    float contentBottom = advancedOpen ? 934.0f : 912.0f;
    maxCfgScroll = std::max(0.0f, contentBottom - 934.0f);
    if (cfgScroll < 0) cfgScroll = 0;
    if (cfgScroll > maxCfgScroll) cfgScroll = maxCfgScroll;

    GraphicsState st = g.Save();
    g.SetClip(RectF(DX(21), DY(85), DS(338), DS(854)));

    float saveOY = OY;
    OY -= cfgScroll * K;

    Txt(g, 36, 106, L"连接", fSub, C_FAINT);
    Txt(g, 36, 128, L"API 地址", fLabel, C_MUTED);
    Field(g, ID_FIELD_BASE + F_BASE, DR(36, 144, 344, 178));
    {
        // 地址预设下拉：只占字段右侧箭头区域
        RectF ab = DR(312, 144, 344, 178);
        hits[ID_BASE_ARROW] = ab;
        bool open = (openCombo == F_BASE);
        bool ah = InRect(ab, mouse);
        float cx = DX(329), cy = DY(161);
        PointF pts[3] = {
            PointF(cx - DS(4), cy - DS(2)),
            PointF(cx + DS(4), cy - DS(2)),
            PointF(cx, cy + DS(3)),
        };
        SolidBrush b{Color((open || ah) ? C_TEXT : C_MUTED)};
        g.FillPolygon(&b, pts, 3);
    }
    Txt(g, 36, 188, L"API Key", fLabel, C_MUTED);
    Field(g, ID_FIELD_BASE + F_KEY, DR(36, 204, 344, 238));
    Txt(g, 36, 248, L"模型", fLabel, C_MUTED);
    {
        // 获取模型：模型标签行右侧的小按钮
        RectF fb = DR(272, 236, 344, 260);
        hits[ID_FETCH_MODELS] = fb;
        bool bh = InRect(fb, mouse);
        bool busy = modelsBusy.load();
        ARGB fc = busy ? C_FAINT : (bh ? C_ACCENT : 0xFFCFA08F);
        Txt(g, 344, 248, busy ? L"获取中…" : L"获取模型", fLabel, fc, AL_RIGHT, 120);
    }
    Field(g, ID_FIELD_BASE + F_MODEL, DR(36, 264, 344, 298));

    float y = 314;
    HLine(g, 36, 344, y);
    y += 12;
    Txt(g, 36, y, L"烧法", fSub, C_FAINT);
    y += 24;

    static const wchar_t* descs[5] = {
        L"每轮重置上下文", L"保留全部历史", L"上轮内容复制 N 份", L"复述全文再扩写", L"整段历史 ×N 翻倍"
    };
    for (int i = 0; i < 5; ++i) {
        float cy = y + 15 + i * 34;
        bool sel = (iMode == i);
        int id = ID_MODE_ROW_BASE + i;
        RectF row = DR(36, cy - 15, 344, cy + 15);
        hits[id] = row;
        bool hov = InRect(row, mouse);
        if (sel) FillRound(g, row, DS(6), C_RAISE);
        else if (hov) FillRound(g, row, DS(6), 0xFF191C23);

        float cx = 48;
        if (sel) {
            SolidBrush b{Color(C_ACCENT)};
            g.FillEllipse(&b, RectF(DX(cx - 5), DY(cy - 5), DS(10), DS(10)));
            SolidBrush b2{Color(C_RAISE)};
            g.FillEllipse(&b2, RectF(DX(cx - 2), DY(cy - 2), DS(4), DS(4)));
        } else {
            Pen pen(Color(C_LINE2), std::max(1.0f, DS(1.2f)));
            g.DrawEllipse(&pen, RectF(DX(cx - 5), DY(cy - 5), DS(10), DS(10)));
        }
        Txt(g, 62, cy, kModeNames[i], fMonoB, sel ? C_TEXT : C_MUTED, AL_LEFT, 120);
        Txt(g, 344, cy, descs[i], fLabel, sel ? C_MUTED : C_FAINT, AL_RIGHT, 200);
    }
    y += 178;

    HLine(g, 36, 344, y);
    y += 12;
    Txt(g, 36, y, L"参数", fSub, C_FAINT);
    y += 22;

    // 行 1：单轮 token / 放大倍数
    Txt(g, 36, y, L"单轮 token", fLabel, C_MUTED);
    Field(g, ID_FIELD_BASE + F_MAXTOK, DR(36, y + 16, 182, y + 50));
    Txt(g, 198, y, L"放大倍数", fLabel, C_MUTED);
    Field(g, ID_FIELD_BASE + F_STUFF, DR(198, y + 16, 344, y + 50));
    y += 58;

    // 行 2：轮间隔 / 最大轮数
    Txt(g, 36, y, L"轮间隔 (s)", fLabel, C_MUTED);
    Field(g, ID_FIELD_BASE + F_SLEEP, DR(36, y + 16, 182, y + 50));
    Txt(g, 198, y, L"最大轮数", fLabel, C_MUTED);
    Field(g, ID_FIELD_BASE + F_ROUNDS, DR(198, y + 16, 344, y + 50));
    y += 60;

    Txt(g, 36, y, L"预算 token", fLabel, C_MUTED);
    Field(g, ID_FIELD_BASE + F_BUDGET, DR(36, y + 16, 344, y + 50));
    y += 58;

    Txt(g, 36, y, L"prompt 上限", fLabel, C_MUTED);
    Field(g, ID_FIELD_BASE + F_MAXPROMPT, DR(36, y + 16, 344, y + 50));
    y += 64;

    HLine(g, 36, 344, y);
    y += 22;

    // 单价与温度（折叠行）
    {
        RectF adv = DR(36, y - 18, 344, y + 20);
        hits[ID_ADV_TOGGLE] = adv;
        bool ah = InRect(adv, mouse);
        Txt(g, 36, y, L"单价与温度", fInput, C_TEXT);
        Txt(g, 330, y, advancedOpen ? L"收起" : L"展开", fLabel, ah ? C_TEXT : C_MUTED, AL_RIGHT);
        float cx = 340, cy = y;
        SolidBrush b{Color(C_MUTED)};
        PointF pts[3];
        if (advancedOpen) {
            pts[0] = PointF(DX(cx - 4), DY(cy + 2));
            pts[1] = PointF(DX(cx + 4), DY(cy + 2));
            pts[2] = PointF(DX(cx), DY(cy - 3));
        } else {
            pts[0] = PointF(DX(cx - 4), DY(cy - 2));
            pts[1] = PointF(DX(cx + 4), DY(cy - 2));
            pts[2] = PointF(DX(cx), DY(cy + 3));
        }
        g.FillPolygon(&b, pts, 3);
    }

    if (advancedOpen) {
        float ay = y + 24;
        Txt(g, 36, ay, L"单价 输入", fLabel, C_MUTED);
        Field(g, ID_FIELD_BASE + F_PRICEIN, DR(36, ay + 8, 182, ay + 36));
        Txt(g, 198, ay, L"单价 输出", fLabel, C_MUTED);
        Field(g, ID_FIELD_BASE + F_PRICEOUT, DR(198, ay + 8, 344, ay + 36));
        float ty = ay + 50;
        Txt(g, 36, ty, L"温度", fLabel, C_MUTED);
        Field(g, ID_FIELD_BASE + F_TEMP, DR(36, ty + 8, 344, ty + 36));
    } else {
        Txt(g, 36, y + 56, L"单线程 · 轮间休眠", fSmall, C_FAINT);
        Txt(g, 36, y + 74, L"不会产生并发洪峰", fSmall, C_FAINT);
    }

    OY = saveOY;
    g.Restore(st);
}

// ---------------------------------------------------------------------------
// 中栏：指标带
// ---------------------------------------------------------------------------
void App::DrawKpis(Graphics& g) {
    Panel(g, 380, 84, 1180, 184);

    long long lastTotal = 0;
    if (!roundInfos.empty()) lastTotal = roundInfos.back().p + roundInfos.back().c;

    struct Item { const wchar_t* label; std::wstring value; Font* font; ARGB color; };
    Item items[4] = {
        { L"累计消耗", Num(cumTotal), fNumBig, C_ACCENT },
        { L"本轮", lastTotal ? Num(lastTotal) : std::wstring(L"0"), fNum, C_TEXT },
        { L"速率 tok/s", CompactNum(lastTps), fNum, C_TEXT },
        { L"预计花费", cost > 0 ? Money(cost) : std::wstring(L"—"), fNum, cost > 0 ? C_WARN : C_MUTED },
    };

    for (int i = 0; i < 4; ++i) {
        float x = 396 + i * 192;
        Txt(g, x, 101, items[i].label, fKpiLabel, C_MUTED, AL_LEFT, 180);
        Font* vf = items[i].font;
        if (i == 0 && items[i].value.size() > 9) vf = fNum;
        Txt(g, x, 148, items[i].value, vf, items[i].color, AL_LEFT, 184);
        if (i) {
            Pen pen(Color(C_LINE), std::max(1.0f, DS(1)));
            g.DrawLine(&pen, DX(x - 14), DY(104), DX(x - 14), DY(164));
        }
    }
}

// ---------------------------------------------------------------------------
// 中栏：每轮 token 曲线
// ---------------------------------------------------------------------------
void App::DrawChart(Graphics& g) {
    Panel(g, 380, 200, 1180, 720);

    Txt(g, 398, 226, L"每轮 token 用量", fUib, C_TEXT, AL_LEFT, 240);
    Txt(g, 1162, 226, L"线性刻度", fSub, C_FAINT, AL_RIGHT, 120);
    {
        SolidBrush b{Color(C_ACCENT)};
        g.FillEllipse(&b, RectF(DX(1052 - 3), DY(226 - 3), DS(6), DS(6)));
        Txt(g, 1062, 226, L"本轮总量", fLabel, C_MUTED, AL_LEFT, 120);
    }

    const float x0 = 462, x1 = 1150, y0 = 268, y1 = 642;

    long long mx = 1;
    for (auto v : series) mx = std::max(mx, v);
    long long top = series.empty() ? 300000 : NiceCeil(mx);

    // 横向网格 + y 轴刻度（自下而上：0 → top）
    for (int k = 0; k < 4; ++k) {
        long long tv = (top * k) / 3;
        float yy = y1 - (float)k / 3.0f * (y1 - y0);
        Pen pen(Color(0xFF1E222A), std::max(1.0f, DS(1)));
        pen.SetDashStyle(DashStyleDash);
        g.DrawLine(&pen, DX(x0), DY(yy), DX(x1), DY(yy));
        Txt(g, 444, yy, AxisLabel(tv), fMonoSm, C_FAINT, AL_RIGHT, 80);
    }

    if (series.empty()) {
        Txt(g, (x0 + x1) / 2, (y0 + y1) / 2, L"开跑后，这里逐轮画出 token 曲线", fSub, C_FAINT, AL_CENTER, 500);
        return;
    }

    int n = (int)series.size();
    auto pxAt = [&](int i) -> float {
        if (n <= 1) return (x0 + x1) / 2;
        return x0 + (x1 - x0) * i / (n - 1);
    };
    auto pyAt = [&](int i) -> float {
        double v = (double)series[i] / (double)std::max<long long>(1, top);
        if (v > 1) v = 1;
        return y1 - (float)(v * (y1 - y0));
    };

    // 面积：Alpha 渐变
    {
        GraphicsPath area;
        area.AddLine(DX(pxAt(0)), DY(y1), DX(pxAt(0)), DY(pyAt(0)));
        for (int i = 1; i < n; ++i) area.AddLine(DX(pxAt(i - 1)), DY(pyAt(i - 1)), DX(pxAt(i)), DY(pyAt(i)));
        area.AddLine(DX(pxAt(n - 1)), DY(pyAt(n - 1)), DX(pxAt(n - 1)), DY(y1));
        area.CloseFigure();
        LinearGradientBrush fill(PointF(DX(x0), DY(y0)), PointF(DX(x0), DY(y1)),
                                 Color(0x40FF5C33), Color(0x00FF5C33));
        g.FillPath(&fill, &area);
    }

    // 折线
    if (n > 1) {
        GraphicsPath line;
        for (int i = 1; i < n; ++i) line.AddLine(DX(pxAt(i - 1)), DY(pyAt(i - 1)), DX(pxAt(i)), DY(pyAt(i)));
        Pen lp(Color(C_ACCENT), std::max(1.5f, DS(2.4f)));
        lp.SetLineJoin(LineJoinRound);
        g.DrawPath(&lp, &line);
    }

    // 数据点
    if (n <= 60) {
        SolidBrush dot{Color(C_ACCENT)};
        for (int i = 0; i < n; ++i) {
            float r = (i == n - 1) ? 3.0f : DS(3.0f);
            g.FillEllipse(&dot, RectF(DX(pxAt(i) - r / std::max(K, 0.01f)), DY(pyAt(i) - r / std::max(K, 0.01f)),
                                      DS(r * 2), DS(r * 2)));
        }
    }

    // 最后一个点高亮
    {
        float lx = DX(pxAt(n - 1)), ly = DY(pyAt(n - 1));
        SolidBrush bgB{Color(C_BG)};
        g.FillEllipse(&bgB, RectF(lx - DS(6), ly - DS(6), DS(12), DS(12)));
        SolidBrush accB{Color(C_ACCENT)};
        g.FillEllipse(&accB, RectF(lx - DS(4), ly - DS(4), DS(8), DS(8)));
    }

    // x 轴刻度：点太多时抽稀
    {
        int step = std::max(1, (n + 7) / 8);
        for (int i = 0; i < n; ++i) {
            if (i % step != 0 && i != n - 1) continue;
            Txt(g, pxAt(i), y1 + 26, std::to_wstring(i + 1), fMonoSm, C_FAINT, AL_CENTER, 60);
        }
    }

    // 悬浮明细：最后一轮
    if (!roundInfos.empty()) {
        const RoundInfo& ri = roundInfos.back();
        float lx = DX(pxAt(n - 1)), ly = DY(pyAt(n - 1));
        float cw = DS(200), ch = DS(74);
        float bx = lx - DS(216), by = ly - DS(92);
        if (bx < DX(398)) bx = lx + DS(16);
        if (by < DY(252)) by = ly + DS(18);
        if (bx + cw > DX(1176)) bx = DX(1176) - cw;
        if (by + ch > DY(716)) by = DY(716) - ch;

        RectF card(bx, by, cw, ch);
        FillRound(g, card, DS(7), C_RAISE);
        StrokeRound(g, card, DS(7), C_LINE2);

        wchar_t dtb[32];
        swprintf(dtb, 32, L"%.1f s", ri.dt);
        Text(g, L"第 " + std::to_wstring(ri.round) + L" 轮",
             RectF(bx + DS(12), by + DS(6), DS(90), DS(20)), fUib, C_TEXT, AL_LEFT);
        Text(g, Num(ri.p + ri.c),
             RectF(bx + cw - DS(110), by + DS(6), DS(98), DS(20)), fMonoB, C_ACCENT, AL_RIGHT);
        Text(g, L"输入 " + Num(ri.p) + L" / 输出 " + Num(ri.c),
             RectF(bx + DS(12), by + DS(29), cw - DS(24), DS(18)), fSmall, C_MUTED, AL_LEFT);
        Text(g, L"用时 " + std::wstring(dtb),
             RectF(bx + DS(12), by + DS(49), cw - DS(24), DS(18)), fSmall, C_FAINT, AL_LEFT);
    }
}

// ---------------------------------------------------------------------------
// 中栏：输入 / 输出构成
// ---------------------------------------------------------------------------
void App::DrawComposition(Graphics& g) {
    Panel(g, 380, 736, 1180, 940);
    Txt(g, 398, 760, L"输入 / 输出构成", fUib, C_TEXT, AL_LEFT, 240);

    long long total = std::max<long long>(1, cumTotal);
    double fracOut = (double)cumC / (double)total;
    if (fracOut > 0 && fracOut < 0.012) fracOut = 0.012;
    if (fracOut > 1.0) fracOut = 1.0;

    float bx0 = 398, bx1 = 1162, by = 790;
    float split = bx1 - (bx1 - bx0) * (float)fracOut;
    FillRound(g, DR(bx0, by, split - 2, by + 10), DS(5), 0xFF3A4250);
    FillRound(g, DR(split, by, bx1, by + 10), DS(5), C_ACCENT);

    struct Row { const wchar_t* label; std::wstring val; std::wstring pct; };
    wchar_t pb1[16], pb2[16];
    swprintf(pb1, 16, L"%.1f%%", (double)cumP * 100.0 / (double)total);
    swprintf(pb2, 16, L"%.1f%%", (double)cumC * 100.0 / (double)total);

    Row rows[3] = {
        { L"输入 tokens", Num(cumP), pb1 },
        { L"输出 tokens", Num(cumC), pb2 },
        { L"合计", Num(cumTotal), L"100%" },
    };

    float ry = 834;
    for (int i = 0; i < 3; ++i) {
        Txt(g, 398, ry, rows[i].label, fLabel, C_MUTED, AL_LEFT, 200);
        Txt(g, 1100, ry, rows[i].pct, fMonoSm, C_FAINT, AL_RIGHT, 80);
        Txt(g, 1162, ry, rows[i].val, (i == 2) ? fMonoB : fMono, (i == 2) ? C_TEXT : C_MUTED, AL_RIGHT, 200);
        if (i < 2) HLine(g, 398, 1162, ry + 21);
        ry += 42;
    }
}

// ---------------------------------------------------------------------------
// 右栏：本轮
// ---------------------------------------------------------------------------
void App::DrawRoundPanel(Graphics& g) {
    Panel(g, 1200, 84, 1580, 300);
    Txt(g, 1218, 108, L"本轮", fUib, C_TEXT, AL_LEFT, 120);

    if (rounds > 0) {
        wchar_t nb[16];
        swprintf(nb, 16, L"#%02d", rounds);
        Txt(g, 1562, 108, nb, fMono, C_MUTED, AL_RIGHT, 80);
    }

    const RoundInfo* ri = roundInfos.empty() ? nullptr : &roundInfos.back();
    long long lt = ri ? (ri->p + ri->c) : 0;
    Txt(g, 1218, 150, ri ? Num(lt) : std::wstring(L"—"), fNumMid, C_TEXT, AL_LEFT, 200);
    Txt(g, 1392, 160, L"tokens", fSub, C_FAINT, AL_LEFT, 80);

    long long lp = ri ? ri->p : 0;
    long long lc = ri ? ri->c : 0;
    wchar_t dtb[32];
    if (ri) swprintf(dtb, 32, L"%.1f s", ri->dt);
    else swprintf(dtb, 32, L"—");

    // 行 1：输入 / 输出
    Txt(g, 1218, 208, L"输入", fSmall, C_FAINT, AL_LEFT, 60);
    Txt(g, 1372, 208, ri ? Num(lp) : std::wstring(L"—"), fMono, C_TEXT, AL_RIGHT, 120);
    Txt(g, 1398, 208, L"输出", fSmall, C_FAINT, AL_LEFT, 60);
    Txt(g, 1562, 208, ri ? Num(lc) : std::wstring(L"—"), fMono, C_TEXT, AL_RIGHT, 120);

    // 行 2：用时 / 状态
    Txt(g, 1218, 248, L"用时", fSmall, C_FAINT, AL_LEFT, 60);
    Txt(g, 1372, 248, dtb, fMono, C_TEXT, AL_RIGHT, 120);
    Txt(g, 1398, 248, L"状态", fSmall, C_FAINT, AL_LEFT, 60);
    Txt(g, 1562, 248, ri ? L"完成" : L"—", fInput, ri ? C_GOOD : C_FAINT, AL_RIGHT, 80);
}

// ---------------------------------------------------------------------------
// 右栏：最近轮次
// ---------------------------------------------------------------------------
void App::DrawRecent(Graphics& g) {
    Panel(g, 1200, 316, 1580, 560);
    Txt(g, 1218, 340, L"最近轮次", fUib, C_TEXT, AL_LEFT, 160);
    Txt(g, 1218, 376, L"轮次", fSmall, C_FAINT, AL_LEFT, 100);
    Txt(g, 1480, 376, L"tokens", fSmall, C_FAINT, AL_RIGHT, 120);
    Txt(g, 1562, 376, L"用时", fSmall, C_FAINT, AL_RIGHT, 80);
    HLine(g, 1218, 1562, 394);

    int cnt = (int)roundInfos.size();
    int show = std::min(5, cnt);
    float ry = 414;
    for (int i = 0; i < show; ++i) {
        const RoundInfo& ri = roundInfos[cnt - 1 - i];
        if (i == 0) FillRound(g, DR(1210, ry - 13, 1570, ry + 13), DS(5), C_RAISE);
        wchar_t rb[16], db[32];
        swprintf(rb, 16, L"%02d", ri.round);
        swprintf(db, 32, L"%.1fs", ri.dt);
        Txt(g, 1224, ry, rb, fMono, (i == 0) ? C_ACCENT : C_MUTED, AL_LEFT, 60);
        Txt(g, 1480, ry, Num(ri.p + ri.c), fMono, C_TEXT, AL_RIGHT, 160);
        Txt(g, 1562, ry, db, fMonoSm, C_MUTED, AL_RIGHT, 80);
        ry += 30;
    }

    if (cnt == 0) {
        Txt(g, 1218, 430, L"还没有轮次", fSub, C_FAINT, AL_LEFT, 200);
    }
}

// ---------------------------------------------------------------------------
// 右栏：事件日志
// ---------------------------------------------------------------------------
void App::DrawLog(Graphics& g) {
    Panel(g, 1200, 576, 1580, 940);
    Txt(g, 1218, 602, L"事件日志", fUib, C_TEXT, AL_LEFT, 160);
    HLine(g, 1218, 1562, 628);

    const int maxRows = 9;
    int start = std::max(0, (int)logRows.size() - maxRows);
    float ly = 652;
    for (int i = start; i < (int)logRows.size(); ++i) {
        const LogRow& r = logRows[i];
        ARGB c = C_MUTED;
        if (r.tone == 1) c = C_GOOD;
        else if (r.tone == 2) c = C_WARN;
        else if (r.tone == 3) c = C_BAD;
        Txt(g, 1218, ly, r.ts, fMonoSm, C_FAINT, AL_LEFT, 70);
        Txt(g, 1286, ly, r.msg, fLabel, c, AL_LEFT, 160);
        if (!r.val.empty()) Txt(g, 1562, ly, r.val, fSmall, C_FAINT, AL_RIGHT, 220);
        ly += 32;
    }
    if (logRows.empty()) {
        Txt(g, 1218, 652, L"等待开始，事件会逐条记在这里", fSub, C_FAINT, AL_LEFT, 340);
    }
}

// ---------------------------------------------------------------------------
// 底部状态栏
// ---------------------------------------------------------------------------
void App::DrawStatus(Graphics& g) {
    HLine(g, 20, 1580, 956);

    Config c = MakeConfig();
    std::wstring source = c.base.empty() ? std::wstring(L"离线模拟") : HostOf(c.base);
    std::wstring left = source + L" · " + c.model + L" · " + kModeNames[std::max(0, std::min(c.mode, 4))] +
                        L" ×" + std::to_wstring(c.stuff);
    Txt(g, 24, 978, left, fSub, C_MUTED, AL_LEFT, 700);

    std::wstring mid = std::wstring(L"串行 · 在途请求 ") + (running.load() ? L"1" : L"0");
    Txt(g, 790, 978, mid, fSub, C_MUTED, AL_CENTER, 300);

    if (c.budget > 0) {
        double frac = std::min(1.0, (double)cumTotal / (double)c.budget);
        Txt(g, 1320, 978, L"预算", fSub, C_FAINT, AL_RIGHT, 80);
        FillRound(g, DR(1330, 973, 1470, 981), DS(4), 0xFF23272F);
        float w2 = (float)(140.0 * frac);
        if (w2 > 2) FillRound(g, DR(1330, 973, 1330 + w2, 981), DS(4), C_ACCENT);
        wchar_t pb[16];
        swprintf(pb, 16, L"%.1f%%", frac * 100.0);
        Txt(g, 1482, 978, pb, fMono, C_TEXT, AL_LEFT, 80);
    } else {
        Txt(g, 1562, 978, L"无预算上限", fSub, C_FAINT, AL_RIGHT, 200);
    }
}

// ---------------------------------------------------------------------------
// 下拉浮层：API 地址预设
// ---------------------------------------------------------------------------
void App::DrawComboOverlay(Graphics& g) {
    if (openCombo != F_BASE) return;
    auto it = hits.find(ID_FIELD_BASE + F_BASE);
    if (it == hits.end()) return;
    RectF base = it->second;

    int count = kPresetCount;
    float itemH = DS(26);
    float h = itemH * count + DS(8);
    RectF box(base.X, base.GetBottom() + DS(4), base.Width, h);
    if (box.GetBottom() > DY(940)) box.Y = base.Y - h - DS(4);

    FillRound(g, RectF(box.X + DS(1), box.Y + DS(2), box.Width, box.Height), DS(6), 0x60000000);
    FillRound(g, box, DS(6), 0xFF1A1E26);
    StrokeRound(g, box, DS(6), C_LINE2);

    std::wstring curBase = ApiRoot(Trim(fText[F_BASE]));
    for (int i = 0; i < count; ++i) {
        RectF ir(box.X + DS(4), box.Y + DS(4) + itemH * i, box.Width - DS(8), itemH);
        int id = ID_COMBO_BASE + F_BASE * 100 + i;
        comboItems.push_back({ id, ir });
        bool hov = InRect(ir, mouse);
        if (hov) FillRound(g, ir, DS(4), C_RAISE);
        bool sel = (i == 0) ? curBase.empty() : (curBase == kPresets[i].base);
        ARGB col = sel ? C_ACCENT : C_TEXT;
        std::wstring label = (i == 0) ? std::wstring(L"离线模拟 · 不联网") : std::wstring(kPresets[i].name);
        Text(g, label, RectF(ir.X + DS(8), ir.Y, DS(110), ir.Height), fInput, col, AL_LEFT);
        if (i > 0) {
            Text(g, kPresets[i].base, RectF(ir.X + DS(110), ir.Y, ir.Width - DS(118), ir.Height),
                 fMonoSm, C_FAINT, AL_RIGHT);
        }
    }
}

// ---------------------------------------------------------------------------
// 模型列表浮层
// ---------------------------------------------------------------------------
void App::DrawModelOverlay(Graphics& g) {
    modelItems.clear();
    if (!modelPickerOpen) return;
    auto it = hits.find(ID_FIELD_BASE + F_MODEL);
    if (it == hits.end()) return;
    RectF base = it->second;

    std::vector<std::wstring> list;
    {
        std::lock_guard<std::mutex> lk(modelsMu);
        list = fetchedModels;
    }
    int total = (int)list.size();
    if (total == 0) { modelPickerOpen = false; return; }

    const int maxVisible = 9;
    float itemH = DS(28);
    int visible = std::min(maxVisible, total);
    float boxH = itemH * visible + DS(8);
    RectF box(base.X, base.GetBottom() + DS(4), base.Width, boxH);
    if (box.GetBottom() > DY(940)) box.Y = base.Y - boxH - DS(4);

    float maxScroll = std::max(0.0f, (float)(total - maxVisible));
    if (modelScroll < 0) modelScroll = 0;
    if (modelScroll > maxScroll) modelScroll = maxScroll;

    FillRound(g, RectF(box.X + DS(1), box.Y + DS(2), box.Width, box.Height), DS(6), 0x60000000);
    FillRound(g, box, DS(6), 0xFF1A1E26);
    StrokeRound(g, box, DS(6), C_LINE2);

    GraphicsState st = g.Save();
    g.SetClip(RectF(box.X + DS(4), box.Y + DS(4), box.Width - DS(8), box.Height - DS(8)));

    int first = (int)std::floor(modelScroll);
    float frac = modelScroll - (float)first;
    for (int i = first; i < total; ++i) {
        float iy = (float)(i - first) * itemH - frac * itemH;
        if (iy >= box.Height - DS(8)) break;
        RectF ir(box.X + DS(4), box.Y + DS(4) + iy, box.Width - DS(8), itemH);
        int id = ID_MODEL_ITEM_BASE + i;
        modelItems.push_back({ id, ir });
        bool hov = InRect(ir, mouse);
        bool sel = (fText[F_MODEL] == list[i]);
        if (hov) FillRound(g, ir, DS(4), C_RAISE);
        ARGB col = sel ? C_ACCENT : C_TEXT;
        Text(g, list[i], RectF(ir.X + DS(8), ir.Y, ir.Width - DS(16), ir.Height), fMono, col, AL_LEFT);
    }
    g.Restore(st);

    if (total > maxVisible) {
        float trackX = box.GetRight() - DS(4);
        float trackY = box.Y + DS(4);
        float trackH = box.Height - DS(8);
        FillRound(g, RectF(trackX, trackY, DS(2), trackH), DS(1), 0xFF23272F);
        float thumbH = std::max(DS(16), trackH * (float)visible / (float)total);
        float thumbY = trackY + (trackH - thumbH) * (modelScroll / maxScroll);
        FillRound(g, RectF(trackX, thumbY, DS(2), thumbH), DS(1), C_LINE2);
    }
}

// ---------------------------------------------------------------------------
// 右键菜单：粘贴 / 复制 / 剪切 / 清空
// ---------------------------------------------------------------------------
void App::DrawContextMenu(Graphics& g) {
    ctxItems.clear();
    if (ctxField < 0) return;

    static const wchar_t* labels[4] = { L"粘贴", L"复制", L"剪切", L"清空" };
    static const wchar_t* hints[4] = { L"Ctrl+V", L"Ctrl+C", L"Ctrl+X", L"" };

    const float itemH = 30.0f;
    const float mw = 148.0f;
    const float mh = itemH * 4 + 10.0f;
    float mx = ctxX, my = ctxY;
    if (mx + mw > 1580) mx = 1580 - mw;
    if (my + mh > 940) my = 940 - mh;
    if (mx < 20) mx = 20;
    if (my < 20) my = 20;

    FillRound(g, DR(mx + 1, my + 2, mx + mw + 1, my + mh + 2), DS(7), 0x70000000);
    FillRound(g, DR(mx, my, mx + mw, my + mh), DS(7), 0xFF1c202a);
    StrokeRound(g, DR(mx, my, mx + mw, my + mh), DS(7), C_LINE2);

    for (int i = 0; i < 4; ++i) {
        float iy = my + 5 + itemH * i;
        RectF ir = DR(mx + 5, iy, mx + mw - 5, iy + itemH);
        int id = ID_CTX_BASE + i;
        ctxItems.push_back({ id, ir });
        bool hov = InRect(ir, mouse);
        if (hov) FillRound(g, ir, DS(4), C_RAISE);

        bool dim = (i != 0) && editBuf.empty();  // 空内容时复制/剪切/清空无意义
        ARGB col = dim ? C_FAINT : (hov ? C_TEXT : 0xFFD5DBE6);
        if (i == 0) col = dim ? C_FAINT : (hov ? C_ACCENT : 0xFFD5DBE6);
        Text(g, labels[i], RectF(ir.X + DS(10), ir.Y, DS(80), ir.Height), fInput, col, AL_LEFT);
        if (hints[i][0]) {
            Text(g, hints[i], RectF(ir.X + DS(70), ir.Y, ir.Width - DS(80), ir.Height),
                 fMonoSm, C_FAINT, AL_RIGHT);
        }
    }
}

// ---------------------------------------------------------------------------
// 总绘制
// ---------------------------------------------------------------------------
void App::Draw(Graphics& g) {
    hits.clear();
    comboItems.clear();
    if (!fInput) return;

    SolidBrush bg{Color(C_BG)};
    g.FillRectangle(&bg, RectF(0, 0, (REAL)W, (REAL)H));

    DrawHeader(g);
    DrawConfig(g);
    DrawKpis(g);
    DrawChart(g);
    DrawComposition(g);
    DrawRoundPanel(g);
    DrawRecent(g);
    DrawLog(g);
    DrawStatus(g);
    DrawComboOverlay(g);
    DrawModelOverlay(g);
    DrawContextMenu(g);
}

#endif  // UI_V2_INC
