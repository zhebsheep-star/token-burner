#pragma once
#include "engine.hpp"
#include "json.hpp"

namespace api {
inline wstring root(const Settings& cfg) {
    wstring path = cfg.base;
    if (cfg.wire == Anthropic && (path.size() < 3 || path.substr(path.size() - 3) != L"/v1"))
        path += L"/v1";
    return path;
}

inline wstring headers(const Settings& cfg) {
    wstring h = L"Content-Type: application/json\r\n";
    if (cfg.wire == Anthropic)
        h += L"anthropic-version: 2023-06-01\r\nx-api-key: " + cfg.key + L"\r\n";
    else if (!cfg.key.empty()) h += L"Authorization: Bearer " + cfg.key + L"\r\n";
    if (cfg.wire == Responses) h += L"Accept: text/event-stream\r\n";
    return h;
}

struct Handle {
    HINTERNET value;
    ~Handle() { if (value) WinHttpCloseHandle(value); }
    operator HINTERNET() const { return value; }
};

// WinHTTP owns the buffers until the final HANDLE_CLOSING callback.
// Use one operation at a time so Stop can cancel even during the first byte wait.
struct Pending {
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE closed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD error = 0, bytes = 0;
    HINTERNET req = nullptr;
    static void CALLBACK notify(HINTERNET, DWORD_PTR context, DWORD status, LPVOID info, DWORD count) {
        if (!context) return;
        auto& p = *reinterpret_cast<Pending*>(context);
        switch (status) {
            case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: SetEvent(p.closed); return;
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
                p.error = static_cast<WINHTTP_ASYNC_RESULT*>(info)->dwError;
                break;
            case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: p.bytes = count; break;
            case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
            case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: break;
            default: return;
        }
        SetEvent(p.ready);
    }
    bool wait(BOOL ok, Control& control) {
        if (!ok) { error = GetLastError(); return false; }
        while (!control.stop) {
            if (WaitForSingleObject(ready, 40) == WAIT_OBJECT_0) return !error;
        }
        error = ERROR_CANCELLED;
        return false;
    }
    ~Pending() {
        if (req && WinHttpCloseHandle(req)) WaitForSingleObject(closed, INFINITE);
        CloseHandle(ready);
        CloseHandle(closed);
    }
};

struct Result { DWORD status = 0; string body; wstring error; };
using Chunk = std::function<bool(const char*, size_t)>;

inline Result request(const Settings& cfg, const wstring& suffix, const string& data, Control& ctl,
                      const Chunk& consume = {}) {
    Result r;
    r.error = L"无法建立连接，请检查 API 地址";
    const wstring url = root(cfg) + suffix;
    wchar_t hostname[256]{}, path[4096]{};
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = hostname; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) return r;
    Handle session{WinHttpOpen(L"TokenBurner/3.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               nullptr, nullptr, WINHTTP_FLAG_ASYNC)};
    if (!session) return r;
    WinHttpSetTimeouts(session, 10000, 15000, 60000, data.empty() ? 20000 : 300000);
    Handle connection{WinHttpConnect(session, hostname, uc.nPort, 0)};
    if (!connection) return r;
    Handle req{WinHttpOpenRequest(connection, data.empty() ? L"GET" : L"POST", path, nullptr,
              nullptr, nullptr, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)};
    if (!req) return r;
    DWORD disable = WINHTTP_DISABLE_REDIRECTS;
    if (!WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable))) return r;
    auto h = headers(cfg);
    char buffer[16384];
    Pending op;
    DWORD_PTR ctx = reinterpret_cast<DWORD_PTR>(&op);
    if (!op.ready || !op.closed || ctl.stop ||
        !WinHttpSetOption(req, WINHTTP_OPTION_CONTEXT_VALUE, &ctx, sizeof(ctx)) ||
        WinHttpSetStatusCallback(req, Pending::notify, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS |
                                 WINHTTP_CALLBACK_FLAG_HANDLES, 0) == WINHTTP_INVALID_STATUS_CALLBACK) return r;
    op.req = req.value;
    req.value = nullptr;
    if (op.wait(WinHttpSendRequest(op.req, h.c_str(), (DWORD)h.size(), data.empty() ? nullptr :
            (void*)data.data(), (DWORD)data.size(), (DWORD)data.size(), ctx), ctl) &&
        op.wait(WinHttpReceiveResponse(op.req, nullptr), ctl)) {
        DWORD sz = sizeof(r.status);
        if (!WinHttpQueryHeaders(op.req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 nullptr, &r.status, &sz, nullptr)) return r;
        bool success = r.status >= 200 && r.status < 300;
        r.error = success ? L"" : L"HTTP " + to_wstring(r.status);
        if (r.status == 401 || r.status == 403) r.error += L" · 请检查密钥和访问权限";
        size_t size = 0;
        while (!ctl.stop && op.wait(WinHttpReadData(op.req, buffer, sizeof(buffer), nullptr), ctl)) {
            if (!op.bytes) return r;
            size += op.bytes;
            if (!success && size > 65536) return r;
            if (size > 32 * 1024 * 1024) { r.error = L"响应超过 32 MB"; return r; }
            if (success && consume) {
                if (!consume(buffer, op.bytes)) return r;
            } else r.body.append(buffer, op.bytes);
        }
    }
    r.error = ctl.stop ? L"已取消" : L"网络请求失败 · " + to_wstring(op.error);
    return r;
}

inline string body(const Settings& cfg, const ChatLog& chat, int cap) {
    bool stream = cfg.wire == Responses;
    string b = "{\"model\":\"" + json::Escape(U8(cfg.model)) + "\",\"temperature\":" +
        std::to_string(cfg.temperature) + (stream ? ",\"stream\":true,\"max_output_tokens\":" : ",\"max_tokens\":")
        + std::to_string(cap) + (stream ? ",\"input\":[" : ",\"messages\":[");
    for (const auto& m : chat) {
        if (b.back() != '[') b += ',';
        b += m.user ? "{\"role\":\"user\"," : "{\"role\":\"assistant\",";
        b += "\"content\":";
        if (stream) b += m.user ? "[{\"type\":\"input_text\",\"text\":" : "[{\"type\":\"output_text\",\"text\":";
        b += "\"" + json::Escape(m.text) + "\"";
        b += stream ? "}]}" : "}";
    }
    return b + "]}";
}

inline void usage(Reply& reply, const json::Value& u, const ChatLog& chat) {
    Count p = u["prompt_tokens"].count(), c = u["completion_tokens"].count();
    if (p < 0) p = u["input_tokens"].count();
    if (c < 0) c = u["output_tokens"].count();
    if (reply.text.empty() && (p < 0 || c < 0)) throw std::runtime_error("empty result");
    reply.estimated = p < 0 || c < 0;
    reply.input = p >= 0 ? p : estimate(chat);
    reply.output = c >= 0 ? c : (Count)(reply.text.size() + 2) / 3;
}

struct Stream {
    string pending;
    bool complete = false;
    bool feed(const char* p, size_t len, Reply& reply, const ChatLog& chat) {
        pending.append(p, len);
        size_t start = 0, end;
        while ((end = pending.find('\n', start)) != string::npos) {
            string line = pending.substr(start, end - start);
            start = end + 1;
            if (line.compare(0, 5, "data:")) continue;
            line.erase(0, 5);
            if (line.find("[DONE]") != string::npos && line.find('{') == string::npos) break;
            auto ev = json::Parser(line).read();
            auto& type = ev["type"].text;
            if (type == "response.output_text.delta") reply.text += ev["delta"].text;
            else if (type == "response.completed" || type == "response.incomplete") {
                auto& response = ev["response"];
                if (type == "response.incomplete" && response["incomplete_details"]["reason"].text != "max_output_tokens")
                    return false;
                if (reply.text.empty())
                    for (auto& item : response["output"].array)
                        for (auto& part : item["content"].array) reply.text += part["text"].text;
                usage(reply, response["usage"], chat);
                complete = true;
                return false;
            } else if (type == "error" || type == "response.failed") return false;
        }
        pending.erase(0, start);
        return true;
    }
};

inline Reply call(Settings& cfg, const ChatLog& chat, int cap, Control& ctl) {
    Reply reply;
    try {
        bool stream = cfg.wire == Responses;
        bool anthropic = cfg.wire == Anthropic;
        Stream s;
        Chunk callback;
        if (stream) callback = [&](const char* p, size_t n) { return s.feed(p, n, reply, chat); };
        auto r = request(cfg, stream ? L"/responses" : anthropic ? L"/messages" : L"/chat/completions",
                         body(cfg, chat, cap), ctl, callback);
        if (cfg.wire == Auto && !ctl.stop && (r.status == 404 || r.status == 400)) {
            for (char& ch : r.body) ch = (char)tolower((unsigned char)ch);
            if (r.body.find("responses") != string::npos) {
                cfg.wire = Responses;
                return call(cfg, chat, cap, ctl);
            }
        }
        reply.status = r.status;
        reply.error = r.error;
        if (!r.error.empty()) return reply;
        if (stream) {
            if (!s.complete) s.feed("\n", 1, reply, chat);
            if (!s.complete) reply.error = L"流式响应异常结束，未收到完整结果";
        } else {
            auto doc = json::Parser(r.body).read();
            if (anthropic) {
                if (doc["content"].kind != '[') throw std::runtime_error("content");
                for (auto& part : doc["content"].array)
                    if (part["type"].text == "text") reply.text += part["text"].text;
            } else {
                auto& msg = doc["choices"].array.at(0)["message"];
                if (msg.kind != '{') throw std::runtime_error("message");
                reply.text = msg["content"].text;
            }
            usage(reply, doc["usage"], chat);
        }
    } catch (const std::exception&) { reply.error = L"响应格式异常，请检查协议与模型"; }
    return reply;
}

inline Update models(const Settings& cfg, Control& ctl) {
    Update event{Kind::Models, L""};
    if (cfg.base.empty()) {
        event.models = {L"offline-sim", L"offline-sim-fast", L"offline-sim-long"};
        return event;
    }
    auto r = request(cfg, cfg.wire == Anthropic ? L"/models?limit=1000" : L"/models", "", ctl);
    if (!r.error.empty()) return {Kind::Error, r.error};
    try {
        auto doc = json::Parser(r.body).read();
        for (auto& m : doc["data"].array) {
            auto& id = m["id"].text;
            if (!id.empty() && id.size() < 512 && id.find_first_of("\r\n\0", 0, 3) == string::npos)
                event.models.push_back(ToW(id));
        }
        auto& list = event.models;
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
        if (!list.empty()) return event;
    } catch (const std::exception&) {}
    return {Kind::Error, L"未取得模型列表，请手动填写模型名称"};
}
} // namespace api
