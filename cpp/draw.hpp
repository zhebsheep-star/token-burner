#pragma once
static void FillRound(Graphics& g, const RectF& r, float rad, ARGB argb) {
    if (r.Width <= 0 || r.Height <= 0) return;
    GraphicsPath p;
    float d = std::min(rad * 2.0f, std::min(r.Width, r.Height));
    if (d < 1) { SolidBrush b{Color(argb)}; g.FillRectangle(&b, r); return; }
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    p.CloseFigure();
    SolidBrush b{Color(argb)};
    g.FillPath(&b, &p);
}

static void StrokeRound(Graphics& g, const RectF& r, float rad, ARGB argb, float w = 1.0f) {
    if (r.Width <= 0 || r.Height <= 0) return;
    GraphicsPath p;
    float d = std::min(rad * 2.0f, std::min(r.Width, r.Height));
    if (d < 1) { Pen pen(Color(argb), w); g.DrawRectangle(&pen, r); return; }
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    p.CloseFigure();
    Pen pen(Color(argb), w);
    g.DrawPath(&pen, &p);
}

enum Align { AL_LEFT = 0, AL_CENTER = 1, AL_RIGHT = 2 };

static void Text(Graphics& g, const std::wstring& s, const RectF& r, Font* f, ARGB argb,
                 Align a = AL_LEFT, bool wrap = false) {
    if (!f || s.empty()) return;
    SolidBrush br{Color(argb)};
    StringFormat fmt;
    fmt.SetAlignment(a == AL_LEFT ? StringAlignmentNear : (a == AL_CENTER ? StringAlignmentCenter : StringAlignmentFar));
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    if (!wrap) fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    g.DrawString(s.c_str(), (INT)s.size(), f, r, &fmt, &br);
}

// ---------------------------------------------------------------------------
static bool GetEncoderClsid(const WCHAR* mime, CLSID& out) {
    UINT num = 0, size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<BYTE> buf(size);
    ImageCodecInfo* p = (ImageCodecInfo*)buf.data();
    GetImageEncoders(num, size, p);
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(p[i].MimeType, mime) == 0) {
            out = p[i].Clsid;
            return true;
        }
    }
    return false;
}



namespace theme {
constexpr ARGB bg = 0xff0e1014, panel = 0xff181b21, rail = 0xff14171c, border = 0xff2a2e37,
    box = 0xff101217, raised = 0xff252932, edge = 0xff363b46, ink = 0xfff4f5f7,
    label = 0xffbac1ce, muted = 0xff939cac, orange = 0xffff8149, amber = 0xffffba61,
    blue = 0xff809cff, green = 0xff51d9a5, red = 0xffff7770, purple = 0xffb39afb;
}

inline wstring decimal(double d, int precision = 1) {
    wchar_t s[64];
    swprintf(s, 64, L"%.*f", precision, d);
    return s;
}
inline wstring timerText(Count s) {
    wchar_t t[64];
    swprintf(t, 64, L"%02lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60);
    return t;
}
inline wstring shortNumber(double d) {
    if (d < 1000) return Num((Count)d);
    double unit = d >= 1e9 ? 1e9 : d >= 1e6 ? 1e6 : 1e3;
    return decimal(d/unit, fmod(d,unit) == 0 ? 0 : 1) + (unit == 1e9 ? L"B" : unit == 1e6 ? L"M" : L"K");
}

enum Icon { Flame, Link, Sliders, Play, Pause, Stop, Chevron, Prev, Next, Refresh, Lock,
            Layers, Gauge, Repeat, Coin, Chart, PieIcon, Export, Check, Arrow, Clock };

struct Canvas {
    Graphics& g;
    std::map<int, std::unique_ptr<Font>> fonts;
    explicit Canvas(Graphics& graphics) : g(graphics) {
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
    }
    void text(float x,float cy,float w, const wstring& s,int px=14, ARGB color=theme::ink,
              bool bold=false, Align align=AL_LEFT, bool latin=false) {
        int key = px*4 + bold*2 + latin;
        auto& font = fonts[key];
        if (!font) font = std::make_unique<Font>(latin ? L"Segoe UI" : L"Microsoft YaHei UI",
                                                 (float)px, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        Text(g,s,{x,cy-px,w,2.f*px},font.get(),color,align);
    }
    void rect(RectF r,ARGB color,float radius=0,ARGB outline=0) {
        FillRound(g,r,radius,color);
        if (outline) StrokeRound(g,r,radius,outline);
    }
    void card(RectF r) { rect(r,theme::panel,14,theme::border); }
    void line(float x,float y,float x2,float y2,ARGB color=theme::border,float width=1,bool dashed=false) {
        Pen p(Color(color),width);
        if (dashed) p.SetDashStyle(DashStyleDash);
        g.DrawLine(&p,x,y,x2,y2);
    }
    void dot(float x,float y,float r,ARGB color) {
        SolidBrush brush{Color(color)};
        g.FillEllipse(&brush,x-r,y-r,2*r,2*r);
    }
    void icon(Icon id, float x, float y, float size, ARGB color) {
        auto state = g.Save();
        g.TranslateTransform(x-size/2,y-size/2);
        g.ScaleTransform(size/24,size/24);
        Pen pen(Color(color),1.9f);
        pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
        pen.SetLineJoin(LineJoinRound);
        SolidBrush b{Color(color)};
        auto path = [&](std::initializer_list<PointF> pts) { g.DrawLines(&pen,pts.begin(),(int)pts.size()); };
        auto ring = [&](float cx,float cy,float r) { g.DrawEllipse(&pen,cx-r,cy-r,2*r,2*r); };
        switch (id) {
            case Flame: {
                GraphicsPath p;
                p.AddBezier(11,1,13,7,4,8,4,15);
                p.AddBezier(4,15,4,25,20,25,20,14);
                p.AddBezier(20,14,20,10,18,8,17,7);
                p.AddBezier(17,7,17,9,16,10,15,10);
                p.AddBezier(15,10,16,6,14,3,11,1);
                g.FillPath(&b,&p);
                GraphicsPath cut;
                cut.AddBezier(12,13,12,15,9,16,9,19);
                cut.AddBezier(9,19,10,23,15,22,15,18);
                cut.AddBezier(15,18,15,16,14,15,12,13);
                SolidBrush hot{Color(theme::orange)};
                g.FillPath(&hot,&cut);
                break;
            }
            case Play: { PointF pts[]={{6,3},{21,12},{6,21}}; g.FillPolygon(&b,pts,3); break; }
            case Pause: rect({5,4,5,16},color,1); rect({14,4,5,16},color,1); break;
            case Stop: rect({4,4,16,16},color,3); break;
            case Chevron: path({{6,9},{12,15},{18,9}}); break;
            case Prev: path({{15,6},{9,12},{15,18}}); break;
            case Next: path({{9,6},{15,12},{9,18}}); break;
            case Check: path({{4,12},{9,17},{20,6}}); break;
            case Repeat: case Refresh:
                g.DrawArc(&pen,3,3,18,18,30,130); g.DrawArc(&pen,3,3,18,18,210,130);
                path({{21,3},{21,9},{15,9}}); path({{3,21},{3,15},{9,15}}); break;
            case Link:
                path({{8,3},{8,8},{16,8},{16,3}}); path({{5,8},{19,8}});
                path({{6,8},{6,13},{9,16},{15,16},{18,13},{18,8}}); path({{12,16},{12,21}}); break;
            case Sliders:
                for (int i=0;i<3;++i) {
                    float cy=5.f+i*7, cx=i==1?16.f:8.f;
                    path({{3,cy},{cx-2.5f,cy}}); path({{cx+2.5f,cy},{21,cy}}); ring(cx,cy,2.5f);
                } break;
            case Layers:
                path({{2,7},{12,2},{22,7},{12,12},{2,7}});
                path({{2,12},{12,17},{22,12}}); path({{2,17},{12,22},{22,17}}); break;
            case Gauge: g.DrawArc(&pen,2,4,20,20,150,240); path({{12,14},{17,9}}); dot(12,14,1.7f,color); break;
            case Clock: ring(12,12,9); path({{12,6},{12,12},{16,14}}); break;
            case Coin: ring(12,12,10); path({{15,8},{10,8},{9,10},{10,12},{14,12},{15,14},{14,16},{9,16}});
                path({{12,6},{12,8}}); path({{12,16},{12,18}}); break;
            case Chart: path({{2,17},{8,10},{12,14},{21,5}}); path({{15,5},{21,5},{21,11}}); break;
            case PieIcon: g.DrawArc(&pen,2,3,18,18,0,270); path({{11,3},{11,12},{20,12}});
                g.DrawArc(&pen,6,1,16,16,270,90); path({{14,1},{14,9},{22,9}}); break;
            case Lock: g.DrawArc(&pen,7,3,10,12,180,180); StrokeRound(g,{5,9,14,12},2,color,2);
                path({{12,13},{12,16}}); break;
            case Export: path({{12,3},{12,15},{7,10}}); path({{12,15},{17,10}});
                path({{4,15},{4,20},{20,20},{20,15}}); break;
            case Arrow: path({{4,12},{20,12},{14,6}}); path({{20,12},{14,18}}); break;
        }
        g.Restore(state);
    }
};


