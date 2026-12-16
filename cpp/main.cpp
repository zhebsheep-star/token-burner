// ===========================================================================
//  Token Burner — 原生 Win32 桌面应用（C++ / GDI+ / WinHTTP）
//  单线程串行调用，只消耗 token，不做压力测试。
//  编译：见 build.ps1
// ===========================================================================
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00

#include <windows.h>
#include <windowsx.h>
#include <winhttp.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace Gdiplus;

// ---------------------------------------------------------------------------
// 调色板：暖炭灰基底 + 单一橙红强调。没有渐变文字，没有玻璃拟态。
// ---------------------------------------------------------------------------
static const ARGB C_BG      = 0xFF0C0D10;  // 窗口底
static const ARGB C_PANEL   = 0xFF15171D;  // 面板
static const ARGB C_SUNKEN  = 0xFF0A0C11;  // 凹陷区（输入框 / 图表 / 日志）
static const ARGB C_RAISE   = 0xFF1C1F27;  // hover 抬升
static const ARGB C_LINE    = 0xFF232A35;  // 分隔线
static const ARGB C_LINE2   = 0xFF3A4353;  // 控件描边
static const ARGB C_TEXT    = 0xFFE9EBF1;
static const ARGB C_MUTED   = 0xFF8791A3;
static const ARGB C_FAINT   = 0xFF5C6474;
static const ARGB C_ACCENT  = 0xFFFF5C33;
static const ARGB C_ACCENT2 = 0xFFFFA033;
static const ARGB C_GOOD    = 0xFF34D399;
static const ARGB C_WARN    = 0xFFFBBF24;
static const ARGB C_BAD     = 0xFFF87171;

static HINSTANCE g_inst = nullptr;
static ULONG_PTR g_gdiplusToken = 0;
static Font* MakeFont(const wchar_t* family, float px, int style);

// ---------------------------------------------------------------------------
// 小工具
// ---------------------------------------------------------------------------
static std::string U8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

static std::wstring ToW(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}

// 千分位
static std::wstring Num(long long v) {
    bool neg = v < 0;
    unsigned long long u = neg ? (unsigned long long)(-(v + 1)) + 1ULL : (unsigned long long)v;
    std::wstring d = std::to_wstring(u);
    std::wstring out;
    int c = 0;
    for (int i = (int)d.size() - 1; i >= 0; --i) {
        out.push_back(d[i]);
        if (++c % 3 == 0 && i > 0) out.push_back(L',');
    }
    if (neg) out.push_back(L'-');
    std::reverse(out.begin(), out.end());
    return out;
}

static std::wstring Money(double v) {
    wchar_t buf[64];
    if (v >= 1.0) swprintf(buf, 64, L"$%.2f", v);
    else if (v >= 0.0001) swprintf(buf, 64, L"$%.4f", v);
    else if (v > 0) swprintf(buf, 64, L"$%.6f", v);
    else return L"$0";
    return buf;
}

static std::wstring Hms(double sec) {
    int s = (int)(sec + 0.5);
    wchar_t buf[32];
    if (s < 60) swprintf(buf, 32, L"%ds", s);
    else if (s < 3600) swprintf(buf, 32, L"%dm%02ds", s / 60, s % 60);
    else swprintf(buf, 32, L"%dh%02dm", s / 3600, (s % 3600) / 60);
    return buf;
}

static std::wstring Trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return L"";
    size_t b = s.find_last_not_of(L" \t\r\n");
    return s.substr(a, b - a + 1);
}

static long long ToLL(const std::wstring& s, long long def = 0) {
    std::wstring t = Trim(s);
    if (t.empty()) return def;
    try { return std::stoll(t); } catch (...) { return def; }
}

static double ToD(const std::wstring& s, double def = 0) {
    std::wstring t = Trim(s);
    if (t.empty()) return def;
    try { return std::stod(t); } catch (...) { return def; }
}

// 圆角矩形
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
// 极简 JSON：只做本程序需要的取值，够用且零依赖
// ---------------------------------------------------------------------------
namespace mini {

static void SkipWs(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
}

// 从 i（指向 '"'）读取一个字符串，解转义到 out
static bool ReadString(const std::string& s, size_t& i, std::string& out) {
    out.clear();
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    while (i < s.size()) {
        char c = s[i++];
        if (c == '"') return true;
        if (c != '\\') { out.push_back(c); continue; }
        if (i >= s.size()) return false;
        char e = s[i++];
        switch (e) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                if (i + 4 > s.size()) return false;
                unsigned cp = 0;
                for (int k = 0; k < 4; ++k) {
                    char h = s[i + k];
                    cp <<= 4;
                    if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                }
                i += 4;
                // 代理对
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                    unsigned lo = 0;
                    for (int k = 0; k < 4; ++k) {
                        char h = s[i + 2 + k];
                        lo <<= 4;
                        if (h >= '0' && h <= '9') lo |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') lo |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') lo |= (unsigned)(h - 'A' + 10);
                    }
                    i += 6;
                    unsigned full = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    // utf8
                    out.push_back((char)(0xF0 | (full >> 18)));
                    out.push_back((char)(0x80 | ((full >> 12) & 0x3F)));
                    out.push_back((char)(0x80 | ((full >> 6) & 0x3F)));
                    out.push_back((char)(0x80 | (full & 0x3F)));
                } else if (cp < 0x80) {
                    out.push_back((char)cp);
                } else if (cp < 0x800) {
                    out.push_back((char)(0xC0 | (cp >> 6)));
                    out.push_back((char)(0x80 | (cp & 0x3F)));
                } else {
                    out.push_back((char)(0xE0 | (cp >> 12)));
                    out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
                    out.push_back((char)(0x80 | (cp & 0x3F)));
                }
                break;
            }
            default: out.push_back(e); break;
        }
    }
    return false;
}

// 找 "key" 之后的第一处值
static bool FindValuePos(const std::string& s, const char* key, size_t& pos) {
    std::string pat = "\"";
    pat += key;
    pat += "\"";
    size_t p = 0;
    while ((p = s.find(pat, p)) != std::string::npos) {
        size_t q = p + pat.size();
        SkipWs(s, q);
        if (q < s.size() && s[q] == ':') { pos = q + 1; return true; }
        p += pat.size();
    }
    return false;
}

static bool Number(const std::string& s, const char* key, long long& out) {
    size_t pos;
    if (!FindValuePos(s, key, pos)) return false;
    SkipWs(s, pos);
    size_t st = pos;
    if (pos < s.size() && (s[pos] == '-' || s[pos] == '+')) ++pos;
    while (pos < s.size() && ((s[pos] >= '0' && s[pos] <= '9') || s[pos] == '.' ||
                              s[pos] == 'e' || s[pos] == 'E' || s[pos] == '-' || s[pos] == '+')) ++pos;
    if (pos == st) return false;
    try { out = (long long)std::stod(s.substr(st, pos - st)); return true; } catch (...) { return false; }
}

static bool Dbl(const std::string& s, const char* key, double& out) {
    size_t pos;
    if (!FindValuePos(s, key, pos)) return false;
    SkipWs(s, pos);
    size_t st = pos;
    if (pos < s.size() && (s[pos] == '-' || s[pos] == '+')) ++pos;
    while (pos < s.size() && ((s[pos] >= '0' && s[pos] <= '9') || s[pos] == '.' ||
                              s[pos] == 'e' || s[pos] == 'E' || s[pos] == '-' || s[pos] == '+')) ++pos;
    if (pos == st) return false;
    try { out = std::stod(s.substr(st, pos - st)); return true; } catch (...) { return false; }
}

static bool Str(const std::string& s, const char* key, std::string& out) {
    size_t pos;
    if (!FindValuePos(s, key, pos)) return false;
    SkipWs(s, pos);
    size_t i = pos;
    return ReadString(s, i, out);
}

static std::string Escape(const std::string& in) {
    std::string o;
    o.reserve(in.size() + 16);
    for (unsigned char c : in) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; snprintf(b, 8, "\\u%04x", c); o += b; }
                else o.push_back((char)c);
        }
    }
    return o;
}

}  // namespace mini

// ---------------------------------------------------------------------------
// HTTP（WinHTTP，同步）
// ---------------------------------------------------------------------------
struct HttpResult {
    int status = 0;
    std::string body;
    std::wstring error;
};

static HttpResult HttpRequest(const wchar_t* method, const std::wstring& url, const std::wstring& headers,
                              const std::string& body, int timeoutMs) {
    HttpResult r;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{}, path[2048]{};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;  uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) {
        r.error = L"URL 解析失败";
        return r;
    }
    bool https = uc.nScheme == INTERNET_SCHEME_HTTPS;

    HINTERNET ses = WinHttpOpen(L"TokenBurner/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) { r.error = L"WinHttpOpen 失败"; return r; }
    WinHttpSetTimeouts(ses, 15000, 15000, 30000, timeoutMs);

    HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
    if (!con) { WinHttpCloseHandle(ses); r.error = L"连接失败（检查网络/代理）"; return r; }

    DWORD flags = https ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET req = WinHttpOpenRequest(con, method, path, nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!req) {
        WinHttpCloseHandle(con); WinHttpCloseHandle(ses);
        r.error = L"创建请求失败";
        return r;
    }

    std::wstring h = headers;
    if (!h.empty() && h.compare(h.size() >= 2 ? h.size() - 2 : 0, 2, L"\r\n") != 0) h += L"\r\n";

    BOOL ok;
    if (body.empty()) {
        ok = WinHttpSendRequest(req, h.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : h.c_str(),
                                (DWORD)(h.empty() ? 0 : h.size()), WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    } else {
        ok = WinHttpSendRequest(req, h.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : h.c_str(),
                                (DWORD)(h.empty() ? 0 : h.size()), (LPVOID)body.data(),
                                (DWORD)body.size(), (DWORD)body.size(), 0);
    }
    if (!ok) {
        DWORD e = GetLastError();
        r.error = L"发送失败 err=" + std::to_wstring(e);
        WinHttpCloseHandle(req); WinHttpCloseHandle(con); WinHttpCloseHandle(ses);
        return r;
    }
    if (!WinHttpReceiveResponse(req, nullptr)) {
        DWORD e = GetLastError();
        r.error = (e == ERROR_WINHTTP_TIMEOUT) ? L"请求超时"
                 : (e == ERROR_WINHTTP_NAME_NOT_RESOLVED) ? L"域名解析失败"
                 : L"接收失败 err=" + std::to_wstring(e);
        WinHttpCloseHandle(req); WinHttpCloseHandle(con); WinHttpCloseHandle(ses);
        return r;
    }

    DWORD code = 0, sz = sizeof(code);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
    r.status = (int)code;

    DWORD avail = 0;
    do {
        avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail)) break;
        if (!avail) break;
        std::string chunk(avail, 0);
        DWORD read = 0;
        if (!WinHttpReadData(req, chunk.data(), avail, &read)) break;
        chunk.resize(read);
        r.body += chunk;
        if (r.body.size() > (size_t)16 * 1024 * 1024) break;
    } while (avail > 0);

    WinHttpCloseHandle(req);
    WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return r;
}

static HttpResult HttpPost(const std::wstring& url, const std::wstring& headers,
                           const std::string& body, int timeoutMs) {
    return HttpRequest(L"POST", url, headers, body, timeoutMs);
}

static HttpResult HttpGet(const std::wstring& url, const std::wstring& headers, int timeoutMs) {
    return HttpRequest(L"GET", url, headers, std::string(), timeoutMs);
}

// ---------------------------------------------------------------------------
// 配置 + 预设
// ---------------------------------------------------------------------------
struct Preset { const wchar_t* name; const wchar_t* base; const wchar_t* model; const wchar_t* keyEnv; bool anthropic; };
static const Preset kPresets[] = {
    { L"fake",      L"",                                  L"offline-sim",          L"",                false },
    { L"deepseek",  L"https://api.deepseek.com/v1",        L"deepseek-chat",        L"DEEPSEEK_API_KEY", false },
    { L"openai",    L"https://api.openai.com/v1",          L"gpt-4o-mini",          L"OPENAI_API_KEY",   false },
    { L"moonshot",  L"https://api.moonshot.cn/v1",         L"moonshot-v1-32k",      L"MOONSHOT_API_KEY", false },
    { L"anthropic", L"https://api.anthropic.com",          L"claude-sonnet-4-20250514", L"ANTHROPIC_API_KEY", true },
    { L"ollama",    L"http://127.0.0.1:11434/v1",          L"qwen2.5:7b",           L"",                false },
};
static const int kPresetCount = (int)(sizeof(kPresets) / sizeof(kPresets[0]));

enum Mode { M_FRESH = 0, M_ECHO, M_STUFF, M_FORK, M_PYRAMID };
static const wchar_t* kModeNames[] = { L"fresh", L"echo", L"stuff", L"fork", L"pyramid" };

struct Config {
    std::wstring provider = L"fake";
    std::wstring base, model, key;
    bool anthropic = false;
    int mode = M_FORK;
    int maxTokens = 4096;
    int stuff = 4;
    double sleepSec = 0.5;
    long long rounds = 0;
    long long budget = 0;
    long long maxPrompt = 180000;
    double priceIn = 0, priceOut = 0;
    double temperature = 1.0;
};

// API 地址相关的推断：不再有"后端"选项，协议由地址决定
static std::wstring LowerW(std::wstring s) {
    for (auto& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}
static bool IsAnthropicBase(const std::wstring& base) {
    return LowerW(base).find(L"anthropic") != std::wstring::npos;
}
static bool IsLocalBase(const std::wstring& base) {
    std::wstring b = LowerW(base);
    return b.find(L"127.0.0.1") != std::wstring::npos || b.find(L"localhost") != std::wstring::npos ||
           b.find(L"0.0.0.0") != std::wstring::npos;
}
static bool EndsWithW(const std::wstring& s, const std::wstring& suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}
// API 地址：统一填到 /v1 这一级（也接受 Anthropic 只填域名）
static std::wstring ApiRoot(std::wstring base) {
    while (!base.empty() && base.back() == L'/') base.pop_back();
    return base;
}
static std::wstring ChatUrl(const Config& cfg) {
    std::wstring b = ApiRoot(cfg.base);
    if (cfg.anthropic) return EndsWithW(b, L"/v1") ? b + L"/messages" : b + L"/v1/messages";
    return b + L"/chat/completions";
}
static std::wstring ModelsUrl(const Config& cfg) {
    std::wstring b = ApiRoot(cfg.base);
    if (cfg.anthropic) return EndsWithW(b, L"/v1") ? b + L"/models?limit=1000" : b + L"/v1/models?limit=1000";
    return b + L"/models";
}
static std::wstring HostOf(const std::wstring& base) {
    std::wstring b = base;
    size_t p = b.find(L"://");
    if (p != std::wstring::npos) b = b.substr(p + 3);
    size_t s = b.find(L'/');
    if (s != std::wstring::npos) b = b.substr(0, s);
    return b;
}

// ---------------------------------------------------------------------------
// 事件（worker → UI）
// ---------------------------------------------------------------------------
enum class Ev { Round, Error, Retry, Fatal, End };

struct Event {
    Ev kind = Ev::Round;
    int round = 0;
    long long p = 0, c = 0, cumP = 0, cumC = 0, cumTotal = 0;
    double cost = 0, elapsed = 0, tps = 0;
    bool clipped = false;
    std::wstring msg;
};

// ---------------------------------------------------------------------------
// 燃烧逻辑
// ---------------------------------------------------------------------------
struct Msg { bool user; std::string content; };

static const char* kSeed =
    "写一份《万物操作手册》的完整第一版。要求：分章节，每章不少于 12 条，"
    "每条给出名称、原理、操作步骤、失败场景和补救办法。不要省略，把所有条目全部写出来。";

static const char* kForce[] = {
    "继续，把所有内容完整展开，不要省略任何条目。",
    "继续扩写。逐字复述你上面写过的全部内容，然后给每一节各补 3 条新的细节。",
    "仍然不够。把上面全文原样复述一遍，再逐节补 5 条新的可执行细节，不许省略。",
    "再来一轮：全量复述 + 每节补 5 条。保持结构完整，不许压缩。",
};
static const char* kForkCmd =
    "把你到目前为止输出的全部内容逐字完整复述一遍（一个字都不要省略），"
    "然后在每一节后面各追加 4 条全新的细节。不要总结，不要压缩，直接开写。";

static long long EstTokens(const std::vector<Msg>& v) {
    size_t bytes = 0;
    for (auto& m : v) bytes += m.content.size();
    return (long long)(bytes / 3 + 1);
}

static void BuildMessages(const Config& cfg, const std::vector<Msg>& convo,
                          const std::string& lastText, int rnd, std::vector<Msg>& out) {
    out.clear();
    std::string seed = kSeed;
    static std::atomic<unsigned> rot{0};
    const char* force = kForce[(rot++ / 3) % 4];

    if (cfg.mode == M_FRESH) {
        std::string u = seed;
        if (rnd > 1) u += std::string("\n\n（第 ") + std::to_string(rnd) + " 版，换全新角度重写）" + force;
        out.push_back({ true, u });
        return;
    }
    if (cfg.mode == M_ECHO) {
        if (convo.empty()) out.push_back({ true, seed });
        else { out = convo; out.push_back({ true, force }); }
        return;
    }
    if (cfg.mode == M_STUFF) {
        std::string blob = lastText.empty() ? seed : lastText;
        std::string big;
        for (int i = 0; i < std::max(1, cfg.stuff); ++i) big += blob;
        out.push_back({ true, std::string(seed) + "\n\n=== 已有稿件 ===\n" + big +
                                 "\n\n=== 任务 ===\n" + force });
        return;
    }
    if (cfg.mode == M_PYRAMID) {
        if (convo.empty()) out.push_back({ true, seed });
        else {
            for (int i = 0; i < std::max(2, cfg.stuff); ++i) out.insert(out.end(), convo.begin(), convo.end());
            out.push_back({ true, force });
        }
        return;
    }
    // fork
    if (convo.empty()) out.push_back({ true, seed });
    else { out = convo; out.push_back({ true, kForkCmd }); }
}

static std::string BuildBody(const Config& cfg, const std::vector<Msg>& msgs, int maxTokens) {
    std::string b = "{\"model\":\"" + mini::Escape(U8(cfg.model)) + "\",";
    b += "\"max_tokens\":" + std::to_string(maxTokens) + ",";
    {
        char t[32];
        snprintf(t, 32, "%.2f", cfg.temperature);
        b += std::string("\"temperature\":") + t + ",";
    }
    b += "\"messages\":[";
    for (size_t i = 0; i < msgs.size(); ++i) {
        if (i) b += ",";
        b += "{\"role\":\"";
        b += msgs[i].user ? "user" : "assistant";
        b += "\",\"content\":\"" + mini::Escape(msgs[i].content) + "\"}";
    }
    b += "]}";
    return b;
}

struct ApiOut {
    bool ok = false;
    std::string text;
    long long p = 0, c = 0;
    std::wstring err;
};

static ApiOut CallApi(const Config& cfg, const std::vector<Msg>& msgs, int maxTokens, std::atomic<bool>& stop) {
    ApiOut o;
    if (cfg.provider == L"fake") {
        // 离线模拟：形状与真实响应一致，token 由字符数估算
        long long p = EstTokens(msgs);
        for (int i = 0; i < 12 && !stop; ++i) Sleep(12);
        o.p = p;
        o.c = maxTokens;
        o.text = "离线模拟输出。";
        o.ok = true;
        return o;
    }

    std::string body = BuildBody(cfg, msgs, maxTokens);
    std::wstring url = ChatUrl(cfg);
    std::wstring headers;
    if (cfg.anthropic) {
        headers = L"Content-Type: application/json\r\nanthropic-version: 2023-06-01\r\nx-api-key: " + cfg.key;
    } else {
        if (!cfg.key.empty()) headers = L"Content-Type: application/json\r\nAuthorization: Bearer " + cfg.key;
        else headers = L"Content-Type: application/json";
    }

    if (stop) { o.err = L"已停止"; return o; }
    HttpResult hr = HttpPost(url, headers, body, 300000);
    if (!hr.error.empty()) { o.err = hr.error; return o; }
    if (hr.status < 200 || hr.status >= 300) {
        std::wstring det = ToW(hr.body.substr(0, 400));
        o.err = L"HTTP " + std::to_wstring(hr.status) + L" " + det;
        return o;
    }

    long long p = 0, c = 0;
    std::string txt;
    if (cfg.anthropic) {
        mini::Str(hr.body, "text", txt);
        mini::Number(hr.body, "input_tokens", p);
        mini::Number(hr.body, "output_tokens", c);
    } else {
        mini::Str(hr.body, "content", txt);
        mini::Number(hr.body, "prompt_tokens", p);
        mini::Number(hr.body, "completion_tokens", c);
    }
    if (p <= 0) p = EstTokens(msgs);
    if (c <= 0) c = (long long)(txt.size() / 3 + 1);
    o.text = txt;
    o.p = p;
    o.c = c;
    o.ok = true;
    return o;
}

// ---------------------------------------------------------------------------
// 字段定义
// ---------------------------------------------------------------------------
enum FieldId {
    F_PROV = 0, F_MODEL, F_KEY, F_BASE, F_MODE, F_MAXTOK, F_STUFF, F_SLEEP,
    F_ROUNDS, F_BUDGET, F_MAXPROMPT, F_PRICEIN, F_PRICEOUT, F_TEMP, F_COUNT
};

struct FieldSpec {
    const wchar_t* label;
    bool combo;
    bool numeric;
};

static const FieldSpec kFields[F_COUNT] = {
    { L"后端",       true,  false },
    { L"模型",       false, false },
    { L"API Key",    false, false },
    { L"自定义地址", false, false },
    { L"烧法",       false, false },
    { L"单轮 token", false, true  },
    { L"放大倍数",   false, true  },
    { L"轮间隔 秒",  false, true  },
    { L"最大轮数",   false, true  },
    { L"预算 token", false, true  },
    { L"prompt 上限",false, true  },
    { L"单价 输入",  false, true  },
    { L"单价 输出",  false, true  },
    { L"温度",       false, true  },
};

static const wchar_t* kFieldDefaults[F_COUNT] = {
    L"", L"", L"", L"", L"", L"4096", L"4", L"0.5", L"0", L"0", L"180000", L"0", L"0", L"1.0"
};

static const wchar_t* kModeLabel[] = {
    L"fresh   每轮重置",
    L"echo    全量历史",
    L"stuff   倍数灌回",
    L"fork    复述扩写",
    L"pyramid 历史×N 翻倍",
};

// 控件 id
enum { ID_BTN_START = 1, ID_BTN_STOP = 2, ID_BTN_PAUSE = 3, ID_ADV_TOGGLE = 4, ID_FETCH_MODELS = 5,
       ID_BASE_ARROW = 6,
       ID_FIELD_BASE = 100, ID_MODE_ROW_BASE = 300, ID_COMBO_BASE = 1000, ID_MODEL_ITEM_BASE = 4000,
       ID_CTX_BASE = 5000 };

struct App {
    HWND hwnd = nullptr;
    float S = 1.0f;
    int W = 0, H = 0;

    Font* fTitle = nullptr;
    Font* fSub = nullptr;
    Font* fLabel = nullptr;
    Font* fInput = nullptr;
    Font* fNumBig = nullptr;
    Font* fNum = nullptr;
    Font* fNumMid = nullptr;
    Font* fSmall = nullptr;
    Font* fMono = nullptr;
    Font* fMonoSm = nullptr;
    Font* fKpiLabel = nullptr;
    Font* fUib = nullptr;
    Font* fMonoB = nullptr;

    std::map<int, RectF> hits;
    std::vector<std::pair<int, RectF>> comboItems;

    POINT mouse{ -9999, -9999 };
    int hot = -1;
    int focus = -1;
    std::wstring editBuf;
    int caret = 0;
    int openCombo = -1;
    ULONGLONG caretTick = 0;
    bool caretOn = true;

    std::wstring fText[F_COUNT];
    int iProv = 0;
    int iMode = 4;

    std::thread worker;
    std::atomic<bool> running{ false };
    std::atomic<bool> stopReq{ false };
    std::atomic<bool> paused{ false };
    std::mutex mu;
    std::deque<Event> q;

    long long cumP = 0, cumC = 0, cumTotal = 0;
    double cost = 0, t0 = 0;
    int rounds = 0;
    std::vector<long long> series;

    struct RoundInfo { int round = 0; long long p = 0, c = 0; double dt = 0; };
    std::vector<RoundInfo> roundInfos;
    struct LogRow { std::wstring ts, msg, val; int tone = 0; };
    std::deque<LogRow> logRows;
    double lastTps = 0, lastElapsed = 0;

    std::wstring status = L"就绪";
    bool errorState = false;
    std::wstring lastError;

    // 设计坐标系 1600x1000，按窗口等比缩放
    float K = 1.0f, OX = 0.0f, OY = 0.0f, fontK = 0.0f;
    float cfgScroll = 0.0f, maxCfgScroll = 0.0f;
    bool advancedOpen = false;

    // 模型列表获取
    std::atomic<bool> modelsBusy{ false };
    std::atomic<bool> modelsReady{ false };
    std::mutex modelsMu;
    std::vector<std::wstring> fetchedModels;
    std::wstring fetchedErr;
    std::thread modelThread;
    bool modelPickerOpen = false;
    float modelScroll = 0.0f;
    std::vector<std::pair<int, RectF>> modelItems;

    // 右键菜单
    int ctxField = -1;
    float ctxX = 0, ctxY = 0;
    std::vector<std::pair<int, RectF>> ctxItems;

    // ---- 生命周期 --------------------------------------------------------
    void Init();
    void Destroy();
    void LoadConfig();
    void SaveConfig();
    Config MakeConfig();
    void ResetStats();
    void Start();
    void Stop();
    void PauseToggle();
    void PumpEvents();
    void WorkerRun(Config cfg);
    void UpdateLayout();
    void DeleteFonts();
    void RebuildFonts();
    void AddLog(const std::wstring& msg, const std::wstring& val = L"", int tone = 0);
    void FetchModels();
    void PollModels();

    // ---- 交互 ------------------------------------------------------------
    void OnMouseMove(int x, int y);
    void OnLButtonDown(int x, int y);
    void OnRButtonDown(int x, int y);
    void OnLButtonUp();
    void OnChar(wchar_t ch);
    void OnKey(int vk);
    void PasteClipboard();
    void CopyClipboard(bool cut);
    void CtxAction(int item);
    void CommitEdit();
    int HitTest(int x, int y);

    // ---- 绘制（实现见 ui_v2.inc）-----------------------------------------
    float DX(float v) const { return OX + v * K; }
    float DY(float v) const { return OY + v * K; }
    float DS(float v) const { return v * K; }
    RectF DR(float x0, float y0, float x1, float y1) const {
        return RectF(DX(x0), DY(y0), DS(x1 - x0), DS(y1 - y0));
    }
    void Txt(Graphics& g, float x, float y, const std::wstring& s, Font* f, ARGB c,
             Align a = AL_LEFT, float w = 400);
    void Panel(Graphics& g, float x0, float y0, float x1, float y1);
    void HLine(Graphics& g, float x0, float x1, float y);

    void Draw(Graphics& g);
    void DrawHeader(Graphics& g);
    void DrawConfig(Graphics& g);
    void DrawKpis(Graphics& g);
    void DrawChart(Graphics& g);
    void DrawComposition(Graphics& g);
    void DrawRoundPanel(Graphics& g);
    void DrawRecent(Graphics& g);
    void DrawLog(Graphics& g);
    void DrawStatus(Graphics& g);
    void DrawComboOverlay(Graphics& g);
    void DrawModelOverlay(Graphics& g);
    void DrawContextMenu(Graphics& g);
    void Field(Graphics& g, int id, const RectF& r);
};

static App* g_app = nullptr;
// ---------------------------------------------------------------------------
// 交互
// ---------------------------------------------------------------------------
static bool InRect(const RectF& r, POINT p) {
    return p.x >= r.X && p.x < r.GetRight() && p.y >= r.Y && p.y < r.GetBottom();
}

int App::HitTest(int x, int y) {
    POINT p{ x, y };
    // 浮层优先
    if (ctxField >= 0) {
        for (auto& it : ctxItems) {
            if (InRect(it.second, p)) return it.first;
        }
        // 菜单开着但点在别处：吃掉这次点击，只用来关菜单
        return -2;
    }
    if (modelPickerOpen) {
        for (auto& it : modelItems) {
            if (InRect(it.second, p)) return it.first;
        }
    }
    if (openCombo >= 0) {
        for (auto& it : comboItems) {
            if (InRect(it.second, p)) return it.first;
        }
    }
    for (auto& it : hits) {
        if (InRect(it.second, p)) return it.first;
    }
    return -1;
}

void App::CommitEdit() {
    if (focus >= ID_FIELD_BASE && focus < ID_FIELD_BASE + F_COUNT) {
        fText[focus - ID_FIELD_BASE] = editBuf;
    }
    focus = -1;
}

void App::OnMouseMove(int x, int y) {
    mouse.x = x;
    mouse.y = y;
    hot = HitTest(x, y);
}

void App::OnLButtonDown(int x, int y) {
    mouse.x = x;
    mouse.y = y;
    int id = HitTest(x, y);

    // 右键菜单开着
    if (ctxField >= 0) {
        if (id >= ID_CTX_BASE && id < ID_CTX_BASE + 10) {
            CtxAction(id - ID_CTX_BASE);
        }
        ctxField = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }

    // 点在下拉浮层里
    if (openCombo >= 0) {
        for (auto& it : comboItems) {
            if (it.first == id) {
                int idx = id - ID_COMBO_BASE;
                int comboId = idx / 100;
                int item = idx % 100;
                if (comboId == F_BASE) {
                    if (item >= 0 && item < kPresetCount) {
                        iProv = item;
                        fText[F_BASE] = kPresets[item].base;
                        fText[F_MODEL] = kPresets[item].model;
                    }
                    modelPickerOpen = false;
                }
                openCombo = -1;
                caretTick = GetTickCount64();
                InvalidateRect(hwnd, nullptr, FALSE);
                return;
            }
        }
        openCombo = -1;
    }

    // 点在下拉的模型列表里
    if (modelPickerOpen) {
        for (auto& it : modelItems) {
            if (it.first == id) {
                int idx = it.first - ID_MODEL_ITEM_BASE;
                {
                    std::lock_guard<std::mutex> lk(modelsMu);
                    if (idx >= 0 && idx < (int)fetchedModels.size()) fText[F_MODEL] = fetchedModels[idx];
                }
                modelPickerOpen = false;
                caretTick = GetTickCount64();
                InvalidateRect(hwnd, nullptr, FALSE);
                return;
            }
        }
        modelPickerOpen = false;  // 点外面：关掉，继续处理这次点击
    }

    if (id == ID_BTN_START) {
        CommitEdit();
        Start();
    } else if (id == ID_BTN_STOP) {
        CommitEdit();
        Stop();
    } else if (id == ID_BTN_PAUSE) {
        CommitEdit();
        PauseToggle();
    } else if (id == ID_FETCH_MODELS) {
        CommitEdit();
        openCombo = -1;
        FetchModels();
    } else if (id == ID_BASE_ARROW) {
        CommitEdit();
        modelPickerOpen = false;
        openCombo = (openCombo == F_BASE) ? -1 : F_BASE;
    } else if (id == ID_ADV_TOGGLE) {
        CommitEdit();
        advancedOpen = !advancedOpen;
    } else if (id >= ID_MODE_ROW_BASE && id < ID_MODE_ROW_BASE + 5) {
        CommitEdit();
        iMode = id - ID_MODE_ROW_BASE;
    } else if (id >= ID_FIELD_BASE && id < ID_FIELD_BASE + F_COUNT) {
        int f = id - ID_FIELD_BASE;
        CommitEdit();
        {
            focus = id;
            editBuf = fText[f];
            caret = (int)editBuf.size();
            caretTick = GetTickCount64();
            caretOn = true;
        }
    } else {
        CommitEdit();
        openCombo = -1;
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

void App::OnLButtonUp() {}

// 右键：在输入框上弹出上下文菜单
void App::OnRButtonDown(int x, int y) {
    mouse.x = x;
    mouse.y = y;
    int id = HitTest(x, y);
    if (id >= ID_FIELD_BASE && id < ID_FIELD_BASE + F_COUNT) {
        int f = id - ID_FIELD_BASE;
        // 先聚焦该字段，后续操作沿用现有编辑逻辑
        CommitEdit();
        focus = id;
        editBuf = fText[f];
        caret = (int)editBuf.size();
        caretTick = GetTickCount64();
        caretOn = true;
        openCombo = -1;
        modelPickerOpen = false;

        ctxField = f;
        ctxX = (x - OX) / K;
        ctxY = (y - OY) / K;
        ctxItems.clear();
    } else {
        ctxField = -1;
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

void App::CtxAction(int item) {
    if (ctxField < 0) return;
    if (item == 0) {
        PasteClipboard();
    } else if (item == 1) {
        CopyClipboard(false);
    } else if (item == 2) {
        CopyClipboard(true);
    } else if (item == 3) {
        editBuf.clear();
        caret = 0;
        caretTick = GetTickCount64();
        caretOn = true;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    // 菜单操作立即生效，不必等失焦
    if (focus >= ID_FIELD_BASE && focus < ID_FIELD_BASE + F_COUNT) {
        fText[focus - ID_FIELD_BASE] = editBuf;
    }
}

void App::OnChar(wchar_t ch) {
    if (focus < ID_FIELD_BASE) return;
    int f = focus - ID_FIELD_BASE;
    if (ch < 32) return;
    if (kFields[f].numeric) {
        if (!((ch >= L'0' && ch <= L'9') || ch == L'.' || ch == L'-')) return;
    }
    if (editBuf.size() > 512) return;
    editBuf.insert(editBuf.begin() + caret, ch);
    ++caret;
    caretTick = GetTickCount64();
    caretOn = true;
}

// 粘贴：从剪贴板取 Unicode 文本，按字段类型过滤后插入光标处
void App::PasteClipboard() {
    if (focus < ID_FIELD_BASE || focus >= ID_FIELD_BASE + F_COUNT) return;
    int f = focus - ID_FIELD_BASE;
    if (!OpenClipboard(hwnd)) return;
    std::wstring txt;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h));
        if (p) {
            txt = p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    if (txt.empty()) return;

    std::wstring add;
    add.reserve(txt.size());
    for (wchar_t c : txt) {
        if (c < 32) continue;  // 换行、制表符等一律丢掉，避免破坏单行输入
        if (kFields[f].numeric && !((c >= L'0' && c <= L'9') || c == L'.' || c == L'-')) continue;
        add.push_back(c);
    }
    if (add.empty()) return;

    size_t room = editBuf.size() < 512 ? 512 - editBuf.size() : 0;
    if (room == 0) return;
    if (add.size() > room) add.resize(room);

    editBuf.insert((size_t)caret, add);
    caret += (int)add.size();
    caretTick = GetTickCount64();
    caretOn = true;
    InvalidateRect(hwnd, nullptr, FALSE);
}

void App::CopyClipboard(bool cut) {
    if (focus < ID_FIELD_BASE || focus >= ID_FIELD_BASE + F_COUNT) return;
    if (editBuf.empty() && !cut) return;
    if (OpenClipboard(hwnd)) {
        EmptyClipboard();
        size_t n = editBuf.size();
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (n + 1) * sizeof(wchar_t));
        if (h) {
            wchar_t* p = static_cast<wchar_t*>(GlobalLock(h));
            if (p) {
                memcpy(p, editBuf.c_str(), (n + 1) * sizeof(wchar_t));
                GlobalUnlock(h);
                SetClipboardData(CF_UNICODETEXT, h);  // 成功后所有权归系统
            }
        }
        CloseClipboard();
    }
    if (cut) {
        editBuf.clear();
        caret = 0;
    }
    caretTick = GetTickCount64();
    caretOn = true;
    InvalidateRect(hwnd, nullptr, FALSE);
}

void App::OnKey(int vk) {
    if (focus < ID_FIELD_BASE) return;

    // Ctrl+V 粘贴，Ctrl+C 复制，Ctrl+X 剪切；Shift+Insert 也是粘贴
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (ctrl) {
        if (vk == 'V') { PasteClipboard(); return; }
        if (vk == 'C') { CopyClipboard(false); return; }
        if (vk == 'X') { CopyClipboard(true); return; }
        return;
    }
    if ((GetKeyState(VK_SHIFT) & 0x8000) && vk == VK_INSERT) { PasteClipboard(); return; }

    switch (vk) {
        case VK_BACK:
            if (caret > 0) { editBuf.erase(caret - 1, 1); --caret; }
            break;
        case VK_DELETE:
            if (caret < (int)editBuf.size()) editBuf.erase(caret, 1);
            break;
        case VK_LEFT:
            if (caret > 0) --caret;
            break;
        case VK_RIGHT:
            if (caret < (int)editBuf.size()) ++caret;
            break;
        case VK_HOME:
            caret = 0;
            break;
        case VK_END:
            caret = (int)editBuf.size();
            break;
        case VK_RETURN:
            CommitEdit();
            break;
        case VK_ESCAPE:
            focus = -1;
            openCombo = -1;
            ctxField = -1;
            break;
        default:
            return;
    }
    caretTick = GetTickCount64();
    caretOn = true;
    InvalidateRect(hwnd, nullptr, FALSE);
}

// ---------------------------------------------------------------------------
// 绘制（新版布局，实现见 ui_v2.inc）
// ---------------------------------------------------------------------------
#include "ui_v2.inc"

// ---------------------------------------------------------------------------
// 窗口过程
// ---------------------------------------------------------------------------
static void PaintTo(HDC hdc, App* a) {
    Bitmap bmp(a->W, a->H, PixelFormat32bppPARGB);
    {
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        a->Draw(g);
    }
    Graphics gs(hdc);
    gs.DrawImage(&bmp, 0, 0);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* a = (App*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            a = new App();
            a->hwnd = hwnd;
            HDC dc = GetDC(nullptr);
            int dpi = GetDeviceCaps(dc, LOGPIXELSY);
            ReleaseDC(nullptr, dc);
            a->S = dpi / 96.0f;
            if (a->S < 1.0f) a->S = 1.0f;
            a->Init();
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)a);
            SetTimer(hwnd, 1, 33, nullptr);
            return 0;
        }
        case WM_SIZE: {
            if (!a) return 0;
            a->W = LOWORD(lp);
            a->H = HIWORD(lp);
            a->UpdateLayout();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (a && a->W > 0 && a->H > 0) {
                a->PumpEvents();
                PaintTo(hdc, a);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER: {
            if (!a) return 0;
            bool caret = ((GetTickCount64() - a->caretTick) / 530) % 2 == 0;
            bool dirty = false;
            if (caret != a->caretOn) { a->caretOn = caret; dirty = true; }
            if (a->running.load() || a->modelsBusy.load() || a->modelsReady.load() || dirty)
                InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (a) {
                a->OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                int prevHot = a->hot;
                a->hot = a->HitTest(a->mouse.x, a->mouse.y);
                if (prevHot != a->hot) InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (a) a->OnLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_LBUTTONUP:
            if (a) a->OnLButtonUp();
            return 0;
        case WM_RBUTTONDOWN:
            if (a) a->OnRButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_MOUSEWHEEL: {
            if (a) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                ScreenToClient(hwnd, &p);
                if (a->modelPickerOpen) {
                    a->modelScroll -= delta / 120.0f * 3.0f;
                    std::lock_guard<std::mutex> lk(a->modelsMu);
                    float maxScroll = std::max(0.0f, (float)((int)a->fetchedModels.size() - 9));
                    if (a->modelScroll < 0) a->modelScroll = 0;
                    if (a->modelScroll > maxScroll) a->modelScroll = maxScroll;
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else {
                    RectF cfg = a->DR(20, 84, 360, 940);
                    if (InRect(cfg, p)) {
                        a->cfgScroll = std::max(0.0f, a->cfgScroll - delta / 120.0f * 36.0f);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
            }
            return 0;
        }
        case WM_CHAR:
            if (a) {
                a->OnChar((wchar_t)wp);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_KEYDOWN:
            if (a) {
                a->OnKey((int)wp);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR: {
            if (LOWORD(lp) == HTCLIENT && a) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                int id = a->HitTest(p.x, p.y);
                // 只有真正的文本输入框用 I 型光标；后端下拉（F_PROV）与下拉列表项用普通箭头
                bool isText = false;
                if (id >= ID_FIELD_BASE && id < ID_FIELD_BASE + F_COUNT) {
                    isText = ((id - ID_FIELD_BASE) != F_PROV);
                }
                SetCursor(LoadCursor(nullptr, isText ? IDC_IBEAM : IDC_ARROW));
                return TRUE;
            }
            break;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mm = (MINMAXINFO*)lp;
            mm->ptMinTrackSize.x = 1200;
            mm->ptMinTrackSize.y = 760;
            return 0;
        }
        case WM_DESTROY: {
            if (a) {
                KillTimer(hwnd, 1);
                a->Destroy();
                delete a;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
                g_app = nullptr;
            }
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// 离屏渲染自检：验证绘制管线，不依赖屏幕与窗口站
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

static int RenderTest(const wchar_t* outPath) {
    App* a = new App();
    a->S = 1.0f;
    a->W = 1600;
    a->H = 1000;
    a->Init();

    // 真跑一遍 fake 后端：验证 燃烧循环 → 事件回传 → 状态更新 → 曲线绘制 整条链路
    Config cfg;
    cfg.provider = L"fake";
    cfg.mode = M_PYRAMID;
    cfg.maxTokens = 256;
    cfg.stuff = 4;
    cfg.sleepSec = 0;
    cfg.rounds = 6;
    cfg.maxPrompt = 200000;

    a->running = true;
    a->t0 = (double)GetTickCount64() / 1000.0;
    a->WorkerRun(cfg);
    a->PumpEvents();
    a->status = L"运行中";
    a->running = true;  // 渲染成运行态：绿色状态点 + 暂停/停止按钮（与预览一致）

    Bitmap bmp(a->W, a->H, PixelFormat32bppPARGB);
    {
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        a->Draw(g);
    }
    a->running = false;
    CLSID clsid{};
    if (!GetEncoderClsid(L"image/png", clsid)) {
        delete a;
        return 2;
    }
    bmp.Save(outPath, &clsid, nullptr);

    // 同时把统计写出来，便于自动化核对
    FILE* f = _wfopen(L"render.txt", L"w, ccs=UTF-8");
    if (f) {
        fwprintf(f, L"rounds=%d cumTotal=%lld cumP=%lld cumC=%lld cost=%.6f series=%zu logLines=%zu\n",
                 a->rounds, a->cumTotal, a->cumP, a->cumC, a->cost, a->series.size(), a->logRows.size());
        for (auto& l : a->logRows) fwprintf(f, L"%ls  %ls  %ls\n", l.ts.c_str(), l.msg.c_str(), l.val.c_str());
        fclose(f);
    }

    delete a;
    return 0;
}

// ---------------------------------------------------------------------------
// 端到端冒烟：走 Start() → 跑几轮 → Stop() 的真实路径，验证线程与停止信号
// ---------------------------------------------------------------------------
static int SmokeTest() {
    App* a = new App();
    a->S = 1.0f;
    a->W = 1600;
    a->H = 1000;
    a->Init();

    a->iProv = 0;  // fake
    a->iMode = M_PYRAMID;
    a->fText[F_MAXTOK] = L"256";
    a->fText[F_STUFF] = L"4";
    a->fText[F_SLEEP] = L"0.2";
    a->fText[F_ROUNDS] = L"0";

    a->Start();

    // 跑几轮后暂停，确认计数不再增长（最多允许在途的那一轮落地）
    for (int i = 0; i < 5; ++i) { Sleep(100); a->PumpEvents(); }
    a->PauseToggle();
    a->PumpEvents();
    int pausedRounds = a->rounds;
    for (int i = 0; i < 6; ++i) { Sleep(100); a->PumpEvents(); }
    int pausedRoundsAfter = a->rounds;
    a->PauseToggle();  // 继续

    // 让界面线程像平常一样消费事件
    for (int i = 0; i < 10; ++i) {
        Sleep(200);
        a->PumpEvents();
    }
    long long midTotal = a->cumTotal;
    int midRounds = a->rounds;

    double t0 = (double)GetTickCount64() / 1000.0;
    a->Stop();
    for (int i = 0; i < 30 && a->running.load(); ++i) {
        Sleep(100);
        a->PumpEvents();
    }
    double stopLatency = (double)GetTickCount64() / 1000.0 - t0;
    a->PumpEvents();

    FILE* f = _wfopen(L"smoke.txt", L"w, ccs=UTF-8");
    if (f) {
        fwprintf(f, L"started=%d midRounds=%d midTotal=%lld\n", midRounds > 0 ? 1 : 0, midRounds, midTotal);
        fwprintf(f, L"pausedRounds=%d pausedRoundsAfter=%d\n", pausedRounds, pausedRoundsAfter);
        fwprintf(f, L"finalRounds=%d finalTotal=%lld series=%zu logLines=%zu\n",
                 a->rounds, a->cumTotal, a->series.size(), a->logRows.size());
        fwprintf(f, L"running=%d stopLatency=%.2fs status=%ls\n",
                 a->running.load() ? 1 : 0, stopLatency, a->status.c_str());
        fclose(f);
    }
    a->Destroy();
    delete a;
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    g_inst = hInst;

    // 高 DPI 感知（老系统上拿不到这个符号就按系统 DPI 走）
    {
        typedef BOOL(WINAPI * PfnSetCtx)(HANDLE);
        auto fn = (PfnSetCtx)GetProcAddress(GetModuleHandleW(L"user32.dll"),
                                            "SetProcessDpiAwarenessContext");
        if (fn) fn((HANDLE)-4);  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    }

    GdiplusStartupInput gsi;
    GdiplusStartup(&g_gdiplusToken, &gsi, nullptr);

    if (wcsstr(GetCommandLineW(), L"--render-test")) {
        int rc = RenderTest(L"render.png");
        GdiplusShutdown(g_gdiplusToken);
        return rc;
    }
    if (wcsstr(GetCommandLineW(), L"--smoke")) {
        int rc = SmokeTest();
        GdiplusShutdown(g_gdiplusToken);
        return rc;
    }
    if (wcsstr(GetCommandLineW(), L"--test-paste")) {
        auto setClip = [](const std::wstring& s) -> bool {
            for (int attempt = 0; attempt < 20; ++attempt) {
                if (!OpenClipboard(nullptr)) { Sleep(20); continue; }
                EmptyClipboard();
                size_t n = s.size();
                HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (n + 1) * sizeof(wchar_t));
                if (!h) { CloseClipboard(); return false; }
                bool ok = false;
                wchar_t* p = static_cast<wchar_t*>(GlobalLock(h));
                if (p) {
                    memcpy(p, s.c_str(), (n + 1) * sizeof(wchar_t));
                    GlobalUnlock(h);
                    ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
                }
                if (!ok) GlobalFree(h);
                CloseClipboard();
                if (ok) return true;
                Sleep(20);
            }
            return false;
        };
        App* a = new App();
        a->S = 1.0f;
        a->W = 1600;
        a->H = 1000;
        a->Init();
        FILE* f = _wfopen(L"paste.txt", L"w, ccs=UTF-8");
        setClip(L"https://api.example.com/v1\r\n");
        a->focus = ID_FIELD_BASE + F_BASE;
        a->editBuf = L"URL:";
        a->caret = 4;
        a->PasteClipboard();
        if (f) fwprintf(f, L"url=[%ls]\n", a->editBuf.c_str());
        setClip(L"12a3.5-6");
        a->focus = ID_FIELD_BASE + F_MAXTOK;
        a->editBuf = L"4";
        a->caret = 1;
        a->PasteClipboard();
        if (f) { fwprintf(f, L"num=[%ls]\n", a->editBuf.c_str()); fclose(f); }
        // 右键菜单：打开后应有 4 项，命中坐标可被测试
        a->focus = -1;
        {
            // 先画一帧，填充控件命中表（hits）
            Bitmap warm(a->W, a->H, PixelFormat32bppPARGB);
            Graphics gw(&warm);
            gw.SetSmoothingMode(SmoothingModeAntiAlias);
            gw.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            gw.SetPixelOffsetMode(PixelOffsetModeHalf);
            a->Draw(gw);
        }
        a->OnRButtonDown((int)(a->DX(120)), (int)(a->DY(280)));
        {
            Bitmap bmp(a->W, a->H, PixelFormat32bppPARGB);
            {
                Graphics g(&bmp);
                g.SetSmoothingMode(SmoothingModeAntiAlias);
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                g.SetPixelOffsetMode(PixelOffsetModeHalf);
                a->Draw(g);
            }
            CLSID clsid{};
            if (GetEncoderClsid(L"image/png", clsid)) bmp.Save(L"ctxmenu.png", &clsid, nullptr);
        }
        FILE* f2 = _wfopen(L"paste2.txt", L"w, ccs=UTF-8");
        if (f2) {
            fwprintf(f2, L"ctxField=%d items=%zu\n", a->ctxField, a->ctxItems.size());
            fclose(f2);
        }
        a->Destroy();
        delete a;
        GdiplusShutdown(g_gdiplusToken);
        return 0;
    }
    if (wcsstr(GetCommandLineW(), L"--test-models")) {
        // 模型列表自检：连本机 mock（tests/mock_server.py --port 18080）
        App* a = new App();
        a->S = 1.0f;
        a->W = 1600;
        a->H = 1000;
        a->Init();
        a->iProv = 0;  // 地址由 fText[F_BASE] 决定
        a->fText[F_BASE] = L"http://127.0.0.1:18080/v1";
        a->fText[F_MODEL] = L"mock-model-05";
        a->fText[F_KEY] = L"dummy";
        a->FetchModels();
        for (int i = 0; i < 200 && a->modelsBusy.load(); ++i) { Sleep(30); a->PumpEvents(); }
        a->PumpEvents();

        std::vector<std::wstring> ids;
        std::wstring err;
        {
            std::lock_guard<std::mutex> lk(a->modelsMu);
            ids = a->fetchedModels;
            err = a->fetchedErr;
        }
        FILE* f = _wfopen(L"models.txt", L"w, ccs=UTF-8");
        if (f) {
            fwprintf(f, L"picker=%d count=%zu err=%ls\n", a->modelPickerOpen ? 1 : 0, ids.size(), err.c_str());
            for (auto& id : ids) fwprintf(f, L"%ls\n", id.c_str());
            fclose(f);
        }

        {
            Bitmap bmp(a->W, a->H, PixelFormat32bppPARGB);
            {
                Graphics g(&bmp);
                g.SetSmoothingMode(SmoothingModeAntiAlias);
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                g.SetPixelOffsetMode(PixelOffsetModeHalf);
                a->Draw(g);
            }
            CLSID clsid{};
            if (GetEncoderClsid(L"image/png", clsid)) bmp.Save(L"models.png", &clsid, nullptr);
        }  // 位图必须在 GdiplusShutdown 之前析构

        a->Destroy();
        delete a;
        GdiplusShutdown(g_gdiplusToken);
        return 0;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, L"MAINICON");
    wc.hIconSm = wc.hIcon;
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"TokenBurnerWindow";
    RegisterClassExW(&wc);

    HDC dc = GetDC(nullptr);
    int dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    float S = std::max(1.0f, dpi / 96.0f);

    int w = (int)(1600 * S);
    int h = (int)(1000 * S);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int availW = wa.right - wa.left;
    int availH = wa.bottom - wa.top;
    if (w > availW) w = availW - 40;
    if (h > availH) h = availH - 40;
    int x = wa.left + (availW - w) / 2;
    int y = wa.top + (availH - h) / 2;

    HWND hwnd = CreateWindowExW(0, L"TokenBurnerWindow", L"Token Burner",
                                 WS_OVERLAPPEDWINDOW, x, y,
                                 w, h, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) {
        GdiplusShutdown(g_gdiplusToken);
        return 1;
    }

    ShowWindow(hwnd, nCmdShow == SW_SHOWMINIMIZED || nCmdShow == SW_HIDE ? SW_SHOWNORMAL : nCmdShow);
    SetForegroundWindow(hwnd);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(g_gdiplusToken);
    return 0;
}

// ---------------------------------------------------------------------------
// App 实现
// ---------------------------------------------------------------------------
static Font* MakeFont(const wchar_t* family, float px, int style) {
    return new Font(family, px, style, UnitPixel);
}

// 配置落盘：exe 同目录的 ini，下次打开沿用上次的设置
static std::wstring IniPath() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf);
    size_t slash = p.find_last_of(L"\\/");
    if (slash != std::wstring::npos) p = p.substr(0, slash + 1);
    return p + L"tokenburner.ini";
}

void App::LoadConfig() {
    std::wstring ini = IniPath();
    if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    for (int i = 0; i < F_COUNT; ++i) {
        wchar_t key[16], val[1024]{};
        swprintf(key, 16, L"f%d", i);
        GetPrivateProfileStringW(L"fields", key, L"", val, 1024, ini.c_str());
        if (val[0]) fText[i] = val;
    }
    iProv = (int)GetPrivateProfileIntW(L"state", L"prov", iProv, ini.c_str());
    iMode = (int)GetPrivateProfileIntW(L"state", L"mode", iMode, ini.c_str());
    if (iProv < 0 || iProv >= kPresetCount) iProv = 0;
    if (iMode < 0 || iMode > 4) iMode = 3;
}

void App::SaveConfig() {
    std::wstring ini = IniPath();
    for (int i = 0; i < F_COUNT; ++i) {
        wchar_t key[16];
        swprintf(key, 16, L"f%d", i);
        WritePrivateProfileStringW(L"fields", key, fText[i].c_str(), ini.c_str());
    }
    wchar_t b[16];
    swprintf(b, 16, L"%d", iProv);
    WritePrivateProfileStringW(L"state", L"prov", b, ini.c_str());
    swprintf(b, 16, L"%d", iMode);
    WritePrivateProfileStringW(L"state", L"mode", b, ini.c_str());
}

void App::Init() {
    for (int i = 0; i < F_COUNT; ++i) fText[i] = kFieldDefaults[i];
    fText[F_MODEL] = kPresets[0].model;
    fText[F_BASE] = kPresets[0].base;
    iProv = 0;
    iMode = 4;
    fontK = 0.0f;
    UpdateLayout();
}

void App::Destroy() {
    SaveConfig();
    Stop();
    if (worker.joinable()) worker.join();
    if (modelThread.joinable()) modelThread.join();
    DeleteFonts();
}

Config App::MakeConfig() {
    Config c;
    std::wstring base = ApiRoot(Trim(fText[F_BASE]));
    std::wstring model = Trim(fText[F_MODEL]);
    c.base = base;
    c.key = Trim(fText[F_KEY]);
    bool offline = base.empty() || LowerW(base) == L"offline://sim";
    c.provider = offline ? L"fake" : L"openai";
    c.anthropic = !offline && IsAnthropicBase(base);
    c.model = model.empty() ? (offline ? std::wstring(L"offline-sim") : std::wstring()) : model;

    c.mode = std::max(0, std::min(iMode, 4));
    c.maxTokens = (int)std::max<long long>(16, ToLL(fText[F_MAXTOK], 4096));
    c.maxTokens = (int)std::min<long long>(c.maxTokens, 200000);
    c.stuff = (int)std::max<long long>(2, ToLL(fText[F_STUFF], 4));
    c.stuff = (int)std::min<long long>(c.stuff, 64);
    c.sleepSec = std::max(0.0, ToD(fText[F_SLEEP], 0.5));
    c.rounds = std::max<long long>(0, ToLL(fText[F_ROUNDS], 0));
    c.budget = std::max<long long>(0, ToLL(fText[F_BUDGET], 0));
    c.maxPrompt = std::max<long long>(0, ToLL(fText[F_MAXPROMPT], 180000));
    c.priceIn = std::max(0.0, ToD(fText[F_PRICEIN], 0));
    c.priceOut = std::max(0.0, ToD(fText[F_PRICEOUT], 0));
    c.temperature = ToD(fText[F_TEMP], 1.0);
    return c;
}

void App::ResetStats() {
    cumP = cumC = cumTotal = 0;
    cost = 0;
    rounds = 0;
    series.clear();
    roundInfos.clear();
    logRows.clear();
    lastTps = 0;
    lastElapsed = 0;
    errorState = false;
    lastError.clear();
    paused = false;
    std::lock_guard<std::mutex> lk(mu);
    q.clear();
}

void App::Start() {
    if (running.load()) return;
    Config cfg = MakeConfig();

    if (cfg.provider == L"fake") {
        // 离线模拟，不碰网络
    } else {
        if (cfg.key.empty() && !IsLocalBase(cfg.base)) {
            errorState = true;
            lastError = L"缺少 API Key";
            status = L"缺少 API Key";
            AddLog(L"缺少 API Key", L"", 3);
            return;
        }
        if (cfg.base.empty()) {
            errorState = true;
            lastError = L"缺少请求地址";
            status = L"缺少请求地址";
            AddLog(L"缺少请求地址", L"", 3);
            return;
        }
    }

    ResetStats();
    stopReq = false;
    paused = false;
    running = true;
    errorState = false;
    status = L"运行中";
    t0 = (double)GetTickCount64() / 1000.0;
    AddLog(L"开始", std::wstring(kModeNames[std::max(0, std::min(cfg.mode, 4))]) + L" ×" + std::to_wstring(cfg.stuff), 0);
    if (worker.joinable()) worker.join();
    worker = std::thread([this, cfg] { WorkerRun(cfg); });
}

void App::Stop() {
    if (!running.load()) return;
    stopReq = true;
    paused = false;
    status = L"正在停止";
}

void App::PauseToggle() {
    if (!running.load()) return;
    bool p = !paused.load();
    paused = p;
    status = p ? L"已暂停" : L"运行中";
    AddLog(p ? L"已暂停" : L"继续运行", L"", p ? 2 : 0);
}

// ---------------------------------------------------------------------------
// 获取模型列表：GET /models（Anthropic 走 /v1/models）
// ---------------------------------------------------------------------------
void App::FetchModels() {
    if (modelsBusy.load()) return;
    Config cfg = MakeConfig();

    if (cfg.provider == L"fake") {
        // 离线模拟：给一组可直接试用的名字
        {
            std::lock_guard<std::mutex> lk(modelsMu);
            fetchedModels = { L"offline-sim", L"offline-sim-fast", L"offline-sim-long" };
            fetchedErr.clear();
        }
        modelScroll = 0;
        cfgScroll = 0;
        openCombo = -1;
        modelPickerOpen = true;
        AddLog(L"获取模型", L"离线模拟 3 个", 1);
        return;
    }
    if (cfg.key.empty() && !IsLocalBase(cfg.base)) {
        AddLog(L"获取模型失败", L"缺少 API Key", 3);
        return;
    }
    if (cfg.base.empty()) {
        AddLog(L"获取模型失败", L"缺少请求地址", 3);
        return;
    }

    if (modelThread.joinable()) modelThread.join();
    modelsBusy = true;
    modelsReady = false;
    modelPickerOpen = false;
    AddLog(L"获取模型", HostOf(cfg.base), 0);

    modelThread = std::thread([this, cfg] {
        HttpResult hr;
        if (cfg.anthropic) {
            hr = HttpGet(ModelsUrl(cfg),
                         L"x-api-key: " + cfg.key + L"\r\nanthropic-version: 2023-06-01\r\n", 20000);
        } else {
            hr = HttpGet(ModelsUrl(cfg), L"Authorization: Bearer " + cfg.key, 20000);
        }
        std::vector<std::wstring> ids;
        std::wstring err;
        if (!hr.error.empty()) {
            err = hr.error;
        } else if (hr.status < 200 || hr.status >= 300) {
            err = L"HTTP " + std::to_wstring(hr.status);
            std::wstring det = ToW(hr.body.substr(0, 120));
            if (!det.empty()) err += L" " + det;
        } else {
            ExtractModelIds(hr.body, ids);
            std::sort(ids.begin(), ids.end());
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
            if (ids.empty()) err = L"没有返回模型";
        }
        {
            std::lock_guard<std::mutex> lk(modelsMu);
            fetchedModels = ids;
            fetchedErr = err;
        }
        modelsReady = true;
        modelsBusy = false;
    });
}

void App::PollModels() {
    if (!modelsReady.exchange(false)) return;
    if (modelThread.joinable()) modelThread.join();
    std::vector<std::wstring> ids;
    std::wstring err;
    {
        std::lock_guard<std::mutex> lk(modelsMu);
        ids = fetchedModels;
        err = fetchedErr;
    }
    if (!err.empty()) {
        {
            std::lock_guard<std::mutex> lk(modelsMu);
            fetchedModels.clear();
        }
        modelPickerOpen = false;
        AddLog(L"获取模型失败", err, 3);
    } else {
        modelScroll = 0;
        cfgScroll = 0;
        openCombo = -1;
        modelPickerOpen = true;
        AddLog(L"获取模型", std::to_wstring(ids.size()) + L" 个", 1);
    }
}

void App::PumpEvents() {
    PollModels();
    std::deque<Event> local;
    {
        std::lock_guard<std::mutex> lk(mu);
        local.swap(q);
    }
    for (auto& e : local) {
        switch (e.kind) {
            case Ev::Round: {
                rounds = e.round;
                cumP = e.cumP;
                cumC = e.cumC;
                cumTotal = e.cumTotal;
                cost = e.cost;
                lastTps = e.tps;
                RoundInfo ri;
                ri.round = e.round;
                ri.p = e.p;
                ri.c = e.c;
                ri.dt = std::max(0.0, e.elapsed - lastElapsed);
                lastElapsed = e.elapsed;
                series.push_back(e.p + e.c);
                roundInfos.push_back(ri);
                if (roundInfos.size() > 2000) roundInfos.erase(roundInfos.begin());
                if (series.size() > 2000) series.erase(series.begin());
                AddLog(L"第 " + std::to_wstring(e.round) + L" 轮完成", Num(e.p + e.c) + L" tok", 1);
                if (e.clipped) AddLog(L"上下文裁切", L"已触发上限", 2);
                break;
            }
            case Ev::Error:
                errorState = true;
                lastError = e.msg;
                AddLog(L"请求失败", e.msg, 3);
                break;
            case Ev::Retry:
                AddLog(L"退避重试", e.msg, 2);
                break;
            case Ev::Fatal:
                errorState = true;
                lastError = e.msg;
                AddLog(L"已停止", e.msg, 3);
                break;
            case Ev::End:
                status = errorState ? L"已停止（有错误）" : L"已停止";
                break;
        }
    }
    if (!running.load() && worker.joinable()) {
        worker.join();
        if (status == L"运行中") status = L"已停止";
    }
}

void App::WorkerRun(Config cfg) {
    auto nowSec = [] { return (double)GetTickCount64() / 1000.0; };
    double start = nowSec();
    std::vector<Msg> convo;
    std::string lastText;
    int rnd = 0;
    long long cumP2 = 0, cumC2 = 0, cumTotal2 = 0;
    double cost2 = 0;
    double backoff = 1.0;

    auto push = [&](Event e) {
        std::lock_guard<std::mutex> lk(mu);
        q.push_back(std::move(e));
    };
    auto pauseWait = [&]() {
        while (paused.load() && !stopReq.load()) Sleep(50);
    };
    auto nap = [&](double sec) {
        int ms = (int)(sec * 1000);
        int done = 0;
        while (done < ms && !stopReq.load()) {
            if (paused.load()) { Sleep(50); continue; }  // 暂停时不消耗等待时长
            int step = std::min(50, ms - done);
            Sleep(step);
            done += step;
        }
    };

    while (!stopReq.load()) {
        pauseWait();
        if (stopReq.load()) break;
        if (cfg.rounds > 0 && rnd >= cfg.rounds) break;
        if (cfg.budget > 0 && cumTotal2 >= cfg.budget) break;
        ++rnd;

        std::vector<Msg> msgs;
        BuildMessages(cfg, convo, lastText, rnd, msgs);

        bool clipped = false;
        if (cfg.maxPrompt > 0 && EstTokens(msgs) > cfg.maxPrompt) {
            std::vector<Msg> tail;
            int keep = 4;
            for (int i = (int)msgs.size() - 1; i >= 0 && keep > 0; --i, --keep) tail.insert(tail.begin(), msgs[i]);
            while (!tail.empty() && !tail[0].user) tail.erase(tail.begin());
            if (!tail.empty()) msgs = tail;
            clipped = true;
        }

        ApiOut r = CallApi(cfg, msgs, cfg.maxTokens, stopReq);
        if (stopReq.load()) break;

        if (!r.ok) {
            Event e;
            e.kind = Ev::Fatal;
            e.round = rnd;
            e.msg = r.err.empty() ? L"请求失败" : r.err.substr(0, 300);
            push(e);
            if (r.err.find(L"HTTP 401") != std::wstring::npos ||
                r.err.find(L"HTTP 403") != std::wstring::npos) break;
            backoff = std::min(60.0, backoff * 2);
            Event retry;
            retry.kind = Ev::Retry;
            retry.msg = L"退避 " + Hms(backoff) + L" 后重试";
            push(retry);
            nap(backoff);
            continue;
        }
        backoff = 1.0;

        cumP2 += r.p;
        cumC2 += r.c;
        cumTotal2 += r.p + r.c;
        double callCost = r.p / 1e6 * cfg.priceIn + r.c / 1e6 * cfg.priceOut;
        cost2 += callCost;
        double el = nowSec() - start;

        Event e;
        e.kind = Ev::Round;
        e.round = rnd;
        e.p = r.p;
        e.c = r.c;
        e.cumP = cumP2;
        e.cumC = cumC2;
        e.cumTotal = cumTotal2;
        e.cost = cost2;
        e.elapsed = el;
        e.tps = el > 0 ? (double)cumTotal2 / el : 0;
        e.clipped = clipped;
        e.msg = ToW(r.text.substr(0, 120));
        push(e);

        lastText = r.text;
        if (cfg.mode != M_FRESH && cfg.mode != M_STUFF) {
            convo = msgs;
            convo.push_back({ false, r.text });
            if (convo.size() > 80) convo.erase(convo.begin(), convo.begin() + (convo.size() - 80));
        }

        if (cfg.sleepSec > 0) nap(cfg.sleepSec);
    }

    Event end;
    end.kind = Ev::End;
    end.round = rnd;
    end.cumP = cumP2;
    end.cumC = cumC2;
    end.cumTotal = cumTotal2;
    end.cost = cost2;
    end.elapsed = nowSec() - start;
    push(end);
    running = false;
}

