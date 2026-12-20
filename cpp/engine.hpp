#pragma once
#include "common.hpp"

enum Mode { Fresh, Echo, Stuff, Fork, Pyramid };
enum Wire { Auto, Chat, Responses, Anthropic };

struct Settings {
    wstring base, key, model = L"offline-sim", prompt;
    Mode mode = Echo;
    Wire wire = Auto;
    int output = 1024, copies = 3;
    Count rounds = 12, budget = 100000, context = 32000;
    double interval = .6, inputPrice = 0, outputPrice = 0, temperature = 1;
};

struct Turn { bool user; string text; };
using ChatLog = vector<Turn>;

struct Reply {
    string text;
    Count input = 0, output = 0;
    int status = 200;
    wstring error;
    bool estimated = false;
};

struct Round {
    Count n = 0, input = 0, output = 0, total = 0;
    double seconds = 0, elapsed = 0, cost = 0;
    bool clipped = false, estimated = false;
};

enum class Kind { Sample, Retry, Error, End, Models };
struct Update {
    Kind kind;
    wstring message;
    Round sample{};
    vector<wstring> models{};
};

inline double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline Count estimate(const ChatLog& messages) {
    Count bytes = 0;
    for (auto& m : messages) bytes += m.text.size();
    return std::max(1LL, (bytes + 2) / 3);
}

inline void trimBytes(string& s, size_t limit) {
    if (s.size() <= limit) return;
    while (limit && (s[limit] & 0xc0) == 0x80) --limit;
    s.resize(limit);
}

// Keep complete user / assistant pairs, newest first. Never allocate N copies
// of a large conversation before checking the input allowance.
inline ChatLog compose(const Settings& cfg, const ChatLog& history, const string& last,
                       Count n, Count limit, bool& clipped) {
    const string seed = cfg.prompt.empty() ?
        "分章节编写一份完整的城市自然观察手册。每章介绍观察地点、季节、方法、记录样例和注意事项。" : U8(cfg.prompt);
    const string next = cfg.mode == Fork ? "逐字复述此前的全文，为每一节补充四条新的细节。"
        : "请接着写下一章，给出完整的示例和操作步骤。";
    size_t space = (size_t)std::min(4000000LL, limit) * 3;
    string task = history.empty() ? seed : next;
    if (cfg.mode == Fresh && n > 1) task += "\n从全新角度写第 " + std::to_string(n) + " 版。";
    if (cfg.mode == Stuff) {
        const string& source = last.empty() ? seed : last;
        string instruction = "\n" + next;
        const size_t room = space > task.size() + instruction.size() ? space - task.size() - instruction.size() : 0;
        string material;
        for (int i = 0; i < cfg.copies; ++i) {
            size_t count = std::min(room - material.size(), source.size());
            material.append(source, 0, count);
            if (count < source.size()) {
                clipped = true;
                size_t before = material.size() - count;
                size_t cut = count;
                while (cut && (source[cut] & 0xc0) == 0x80) --cut;
                material.resize(before + cut);
                break;
            }
        }
        task += material + instruction;
    }
    if (task.size() > space) {
        trimBytes(task, space);
        clipped = true;
    }
    space -= task.size();
    ChatLog result{{true, std::move(task)}};
    const size_t pairs = history.size() / 2;
    const size_t wanted = pairs * (cfg.mode == Pyramid ? cfg.copies : 1);
    for (size_t i = 0; i < wanted; ++i) {
        const size_t idx = history.size() - 2 * (1 + i % pairs);
        const auto bytes = history[idx].text.size() + history[idx + 1].text.size();
        if (i >= 40 || bytes > space) { clipped = true; break; }
        space -= bytes;
        result.push_back(history[idx + 1]);
        result.push_back(history[idx]);
    }
    std::reverse(result.begin(), result.end());
    return result;
}

struct Control {
    std::atomic<bool> stop{false}, paused{false}, busy{false};
    void reset() { stop = false; paused = false; busy = false; }

    // A pause is effective between calls. Do not spend the delay while paused.
    bool wait(double seconds) {
        while (!stop && (paused || seconds > 0)) {
            if (paused) { Sleep(20); continue; }
            auto start = now();
            Sleep((DWORD)std::clamp(seconds * 1000, 1., 20.));
            seconds -= now() - start;
        }
        return !stop;
    }
};

using Send = std::function<Reply(Settings&, const ChatLog&, int, Control&)>;
using Publish = std::function<void(Update)>;

inline Reply simulate(const ChatLog& messages, int cap, Count n, Control& ctl) {
    Reply r;
    r.input = estimate(messages);
    // Vary completion length and latency while keeping runs reproducible.
    r.output = std::max(1LL, cap * (55 + (n * 31 + n * n % 43) % 46) / 100);
    for (int i = 0; i < 12 + n * 7 % 11 && !ctl.stop; ++i) Sleep(12);
    for (Count i = 0; i < r.output; ++i) r.text += "文";
    return r;
}

inline void runSession(Settings cfg, Control& ctl, const Send& send, const Publish& publish) {
    ChatLog history;
    string last;
    Count n = 0, total = 0;
    double started = now();
    wstring reason = L"手动停止";
    while (!ctl.stop) {
        if (cfg.rounds && n >= cfg.rounds) { reason = L"已完成全部轮次"; break; }
        const Count left = cfg.budget ? cfg.budget - total : LLONG_MAX;
        const int minimum = cfg.base.empty() ? 1 : 16;
        if (left <= minimum) { reason = L"预算已用完或不足一轮"; break; }
        if (!ctl.wait(n ? cfg.interval : 0)) break;
        bool clipped = false;
        Count limit = std::min(left - minimum, cfg.context ? cfg.context : 4000000LL);
        auto messages = compose(cfg, history, last, n + 1, limit, clipped);
        if (messages.back().text.empty()) { reason = L"剩余输入额度不足"; break; }
        int cap = (int)std::min<Count>(cfg.output, left - estimate(messages));
        Reply reply;
        double seconds = 0;
        for (int retry = 0; !ctl.stop && ctl.wait(0); ++retry) {
            ctl.busy = true;
            double t = now();
            reply = cfg.base.empty() ? simulate(messages, cap, n + 1, ctl) : send(cfg, messages, cap, ctl);
            seconds = now() - t;
            ctl.busy = false;
            if (ctl.stop || reply.error.empty()) break;
            if (retry == 3 || (reply.status != 429 && (reply.status < 500 || reply.status > 599))) {
                publish({Kind::Error, reply.error});
                return;
            }
            publish({Kind::Retry, reply.error + L" · " + to_wstring(1 << retry) + L" 秒后重试"});
            if (!ctl.wait(1 << retry)) break;
        }
        if (ctl.stop) break;
        total += reply.input + reply.output;
        double usd = (cfg.inputPrice * reply.input + cfg.outputPrice * reply.output) / 1e6;
        Round record{++n, reply.input, reply.output, total, seconds, now() - started, usd, clipped, reply.estimated};
        publish({Kind::Sample, L"", record});
        if (cfg.mode == Stuff) last = std::move(reply.text);
        if (cfg.mode == Echo || cfg.mode == Fork || cfg.mode == Pyramid) {
            history = std::move(messages);
            if (!reply.text.empty()) history.push_back({false, std::move(reply.text)});
            else history.clear();
        }
    }
    publish({Kind::End, reason});
}
