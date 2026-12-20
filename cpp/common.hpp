#pragma once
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
#include <functional>
#include <mutex>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <stdexcept>
#include <memory>
#include <array>
#include <commdlg.h>
#include <dwmapi.h>
using namespace Gdiplus;
using std::wstring;
using std::string;
using std::vector;
using std::to_wstring;
using Count = long long;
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

inline std::wstring Money(double v) {
    wchar_t buf[64];
    if (v >= 1.0) swprintf(buf, 64, L"$%.2f", v);
    else if (v >= 0.0001) swprintf(buf, 64, L"$%.4f", v);
    else if (v > 0) swprintf(buf, 64, L"$%.6f", v);
    else return L"$0";
    return buf;
}

static std::wstring Trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return L"";
    size_t b = s.find_last_not_of(L" \t\r\n");
    return s.substr(a, b - a + 1);
}


