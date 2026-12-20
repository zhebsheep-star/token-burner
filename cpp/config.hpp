#pragma once
#include "engine.hpp"

struct Preset { const wchar_t *name, *base, *model; };
constexpr Preset presets[] = {
    {L"离线模拟", L"", L"offline-sim"},
    {L"DeepSeek", L"https://api.deepseek.com/v1", L"deepseek-chat"},
    {L"OpenAI", L"https://api.openai.com/v1", L"gpt-4o-mini"},
    {L"Moonshot", L"https://api.moonshot.cn/v1", L"moonshot-v1-32k"},
    {L"Anthropic", L"https://api.anthropic.com", L"claude-sonnet-4-20250514"},
    {L"Ollama", L"http://127.0.0.1:11434/v1", L"qwen2.5:7b"}
};
constexpr const wchar_t* modes[] = {L"每轮重置", L"保留历史", L"复制输出", L"复述扩写", L"倍增历史"};
constexpr const wchar_t* names[] = {L"Fresh", L"Echo", L"Stuff", L"Fork", L"Pyramid"};
constexpr const wchar_t* wires[] = {L"自动识别", L"Chat Completions", L"Responses · 流式", L"Anthropic Messages"};
constexpr const wchar_t* codes[] = {L"auto", L"chat", L"responses", L"anthropic"};

// Keep the previous field numbers when reading settings from the old desktop version.
enum Field { Provider, Model, Key, Base, Strategy, Output, Copies, Interval, Rounds, Budget,
             Context, InputPrice, OutputPrice, Temperature, Protocol, Prompt, FieldCount };

inline wstring directory() {
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr, path, 32768);
    wstring file(path);
    return file.substr(0, file.find_last_of(L"\\/") + 1);
}

struct Form {
    wstring field[FieldCount] = {L"", L"offline-sim", L"", L"", L"", L"1024", L"3", L"0.6",
                                   L"12", L"100000", L"32000", L"0", L"0", L"1", L"auto", L""};
    int mode = Echo, wire = Auto;

    void load() {
        auto path = directory() + L"tokenburner-v3.ini";
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) path = directory() + L"tokenburner.ini";
        for (int i = 1; i < FieldCount; ++i) {
            if (i == Key || i == Strategy) continue;
            wchar_t val[8192]{};
            GetPrivateProfileStringW(L"fields", (L"f" + to_wstring(i)).c_str(), field[i].c_str(), val, 8192, path.c_str());
            field[i] = val;
        }
        mode = std::clamp((int)GetPrivateProfileIntW(L"state", L"mode", Echo, path.c_str()), 0, 4);
        for (int i = 0; i < 4; ++i)
            if (field[Protocol] == codes[i] || field[Protocol] == to_wstring(i)) wire = i;
        if (field[Base] == L"offline://sim") field[Base].clear();
    }

    bool save() {
        auto path = directory() + L"tokenburner-v3.ini";
        auto tmp = path + L"." + to_wstring(GetCurrentProcessId()) + L".tmp";
        auto f = _wfopen(tmp.c_str(), L"wb");
        if (!f) return false;
        wstring ini = L"\ufeff[state]\r\nmode=" + to_wstring(mode) + L"\r\n[fields]\r\n";
        for (int i = 1; i < FieldCount; ++i) {
            if (i == Key || i == Strategy) continue;
            wstring value = i == Protocol ? codes[wire] : field[i];
            if (value.find_first_of(L"\r\n") != wstring::npos) continue;
            ini += L"f" + to_wstring(i) + L"=" + value + L"\r\n";
        }
        bool ok = fwrite(ini.data(), sizeof(wchar_t), ini.size(), f) == ini.size();
        ok = fclose(f) == 0 && ok;
        if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        DeleteFileW(tmp.c_str());
        return false;
    }

    void setBase(wstring address) {
        address = Trim(address);
        while (!address.empty() && address.back() == L'/') address.pop_back();
        if (field[Base] != address) field[Key].clear();
        field[Base] = address;
    }

    double number(int id, const wchar_t* name, double low, double high, bool integer = true) const {
        auto s = Trim(field[id]);
        auto error = wstring(name) + L"需在 " + Num((Count)low) + L" 到 " + Num((Count)high) + L" 之间";
        if (s.empty() || s.find_first_not_of(integer ? L"0123456789" : L"0123456789.") != wstring::npos)
            throw error;
        size_t end;
        double value;
        try { value = std::stod(s, &end); } catch (...) { throw error; }
        if (end != s.size() || value < low || value > high) throw error;
        return value;
    }

    Settings read(bool onlyModels = false) const {
        Settings c;
        c.mode = (Mode)mode;
        c.wire = (Wire)wire;
        c.base = Trim(field[Base]);
        c.model = Trim(field[Model]);
        c.key = Trim(field[Key]);
        c.prompt = Trim(field[Prompt]);
        while (!c.base.empty() && c.base.back() == L'/') c.base.pop_back();
        if (c.base.empty()) {
            c.key.clear();
            if (c.model.empty()) c.model = L"offline-sim";
        } else {
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            wchar_t host[256]{};
            parts.lpszHostName = host;
            parts.dwHostNameLength = 256;
            if (c.base.find_first_of(L"@?#\\ \t\r\n") != wstring::npos ||
                !WinHttpCrackUrl(c.base.c_str(), 0, 0, &parts) || !host[0] ||
                (parts.nScheme != INTERNET_SCHEME_HTTP && parts.nScheme != INTERNET_SCHEME_HTTPS))
                throw wstring(L"请填写完整 API 根地址，不含账号、查询参数或片段");
            wstring domain(host);
            CharLowerBuffW(domain.data(), (DWORD)domain.size());
            bool local = domain == L"localhost" || domain == L"127.0.0.1" || domain == L"::1" || domain == L"[::1]";
            if (c.wire == Auto && domain.find(L"anthropic") != wstring::npos) c.wire = Anthropic;
            if (!local && c.key.empty()) throw wstring(L"请填写 API Key");
            if (c.key.find_first_of(L"\r\n") != wstring::npos) throw wstring(L"密钥格式错误");
        }
        if (onlyModels) return c;
        if (c.model.empty()) throw wstring(L"请输入或获取模型名称");
        c.output = (int)number(Output, L"单轮输出", 16, 200000);
        c.copies = (int)number(Copies, L"放大倍数", 2, 64);
        c.rounds = (Count)number(Rounds, L"最大轮数", 0, 10000000);
        c.budget = (Count)number(Budget, L"预算", 0, 1e13);
        c.context = (Count)number(Context, L"输入上限", 0, 4000000);
        c.interval = number(Interval, L"间隔", 0, 86400, false);
        c.temperature = number(Temperature, L"温度", 0, 2, false);
        c.inputPrice = number(InputPrice, L"输入单价", 0, 1000000, false);
        c.outputPrice = number(OutputPrice, L"输出单价", 0, 1000000, false);
        return c;
    }
};
